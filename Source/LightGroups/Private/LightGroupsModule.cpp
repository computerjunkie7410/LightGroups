#include "LightGroupsRuntimeSubsystem.h"
#include "LightGroupsProbeWidget.h"
#include "LightGroupsRemoteCallObject.h"

#include "Buildables/FGBuildableLightsControlPanel.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FGFactoryClipboard.h"
#include "FGGameMode.h"
#include "FGGameState.h"
#include "FGPlayerController.h"
#include "FGPlayerState.h"
#include "ModLoading/PluginModuleLoader.h"
#include "Modules/ModuleManager.h"
#include "Patching/NativeHookManager.h"
#include "Patching/WidgetBlueprintHookManager.h"
#include "Subsystem/SubsystemActorManager.h"
#include "TimerManager.h"
#include "UI/FGInteractWidget.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY(LogLightGroups);

namespace
{
    const TCHAR* const VanillaLightWindow = TEXT("/Game/FactoryGame/Buildable/Factory/LightsControlPanel/UI/BPW_LightsControlPanel.BPW_LightsControlPanel_C");

    ALightGroupsRuntimeSubsystem* FindRuntimeSubsystem(const AActor& Actor)
    {
        UWorld* World = Actor.GetWorld();
        return World && World->GetNetMode() != NM_Client ? ALightGroupsRuntimeSubsystem::Find(*World) : nullptr;
    }

    void RecordPanelApplication(AFGBuildableLightsControlPanel& Panel)
    {
        if (ALightGroupsRuntimeSubsystem* Runtime = FindRuntimeSubsystem(Panel))
        {
            Runtime->RecordPanelApplication(Panel);
        }
    }

    struct FLightClipboardMembership
    {
        TWeakObjectPtr<ALightGroupsProbeState> State;
        int32 GroupId = 0;
    };

    struct FFactoryPasteContext
    {
        const AFGPlayerState* PlayerState = nullptr;
        const UObject* Target = nullptr;
    };

    UFGFactoryClipboardSettings* FindFactoryClipboardSettings(const AFGPlayerState& PlayerState, UObject& Target)
    {
        using FFactoryClipboard = TMap<TSubclassOf<UObject>, TObjectPtr<UFGFactoryClipboardSettings>>;
        static const FMapProperty* ClipboardProperty = FindFProperty<FMapProperty>(AFGPlayerState::StaticClass(), TEXT("mFactoryClipboard"));
        if (!ClipboardProperty)
        {
            return nullptr;
        }

        const TSubclassOf<UObject> MappingClass = IFGFactoryClipboardInterface::Execute_GetClipboardMappingClass(&Target);
        const FFactoryClipboard* Clipboard = ClipboardProperty->ContainerPtrToValuePtr<FFactoryClipboard>(&PlayerState);
        return Clipboard->FindRef(MappingClass ? MappingClass : TSubclassOf<UObject>(Target.GetClass())).Get();
    }

    void EnableFixtureConfigure(AFGBuildableLightSource& Light)
    {
        static const FName WallLight(TEXT("/Game/FactoryGame/Buildable/Factory/Floodlight/Build_FloodlightWall"));
        static const FName CeilingLight(TEXT("/Game/FactoryGame/Buildable/Factory/CeilingLight/Build_CeilingLight"));
        const FName Package = Light.GetClass()->GetOutermost()->GetFName();
        if (Package != WallLight && Package != CeilingLight)
        {
            return;
        }
        const UWorld* World = Light.GetWorld();
        if (!World || !World->IsGameWorld() || Light.GetIsDismantled())
        {
            return;
        }

        const UClass* BuildableClass = AFGBuildable::StaticClass();
        const FBoolProperty* Usable = FindFProperty<FBoolProperty>(BuildableClass, TEXT("mIsUseable"));
        const FSoftClassProperty* Widget = FindFProperty<FSoftClassProperty>(BuildableClass, TEXT("mInteractWidgetSoftClass"));
        if (!Usable || !Widget)
        {
            UE_LOG(LogLightGroups, Warning, TEXT("Configure interaction fields are unavailable for %s"), *Light.GetName());
            return;
        }

        if (Widget->GetPropertyValue_InContainer(&Light).IsNull())
        {
            // Supply the same interaction settings that the stock street light gets from its Blueprint.
            Widget->SetPropertyValue_InContainer(&Light, FSoftObjectPtr(FSoftObjectPath(VanillaLightWindow)));
            Usable->SetPropertyValue_InContainer(&Light, true);
        }
    }
}

class FLightGroupsModule final : public IModuleInterface
{
public:
    void StartupModule() override
    {
#if !WITH_EDITOR
        GameModeInitialized = FGameModeEvents::GameModeInitializedEvent.AddLambda([](AGameModeBase* GameMode)
        {
            if (AFGGameMode* FactoryMode = Cast<AFGGameMode>(GameMode);
                FactoryMode && !FactoryMode->IsMainMenuGameMode())
            {
                FactoryMode->RegisterRemoteCallObjectClass(ULightGroupsRemoteCallObject::StaticClass());
            }
        });

        WorldInitialized = FWorldDelegates::OnWorldInitializedActors.AddLambda([this](const UWorld::FActorsInitializedParams& Params)
        {
            UWorld& World = *Params.World;
            if (!World.IsGameWorld())
            {
                return;
            }
            if (World.GetNetMode() != NM_DedicatedServer)
            {
                InstallWidgetHook();
            }
            if (FPluginModuleLoader::IsMainMenuWorld(&World))
            {
                return;
            }

            USubsystemActorManager* Subsystems = World.GetSubsystem<USubsystemActorManager>();
            if (Subsystems)
            {
                Subsystems->RegisterSubsystemActor(ALightGroupsProbeState::StaticClass());
                Subsystems->RegisterSubsystemActor(ALightGroupsRuntimeSubsystem::StaticClass());
            }
        });

        EndPlayHook = SUBSCRIBE_UOBJECT_METHOD_AFTER(AFGBuildableLightSource, EndPlay, [](AFGBuildableLightSource* Light, EEndPlayReason::Type Reason)
        {
            if (ALightGroupsRuntimeSubsystem* Runtime = FindRuntimeSubsystem(*Light))
            {
                Runtime->ForgetLight(*Light, Reason);
            }
            if (Reason == EEndPlayReason::Destroyed || Reason == EEndPlayReason::RemovedFromWorld)
            {
                QueueFixturePoolRefresh(*Light);
            }
        });

        CopySettingsHook = SUBSCRIBE_METHOD_AFTER(IFGFactoryClipboardInterface::Execute_CopySettings,
            [this](UFGFactoryClipboardSettings* Settings, UObject* Target)
        {
            const AFGBuildableLightSource* Light = Cast<AFGBuildableLightSource>(Target);
            if (!Light || !Cast<UFGLightSourceClipboardSettings>(Settings))
            {
                return;
            }
            UWorld* World = Light->GetWorld();
            ALightGroupsProbeState* State = World && World->IsGameWorld() ? ALightGroupsProbeState::Find(*World) : nullptr;
            if (!State || !(Light->HasAuthority() ? State->CanEditSavedState() : State->HasRemoteState()))
            {
                return;
            }

            for (auto Entry = ClipboardMemberships.CreateIterator(); Entry; ++Entry)
            {
                if (!Entry.Key().IsValid() || !Entry.Value().State.IsValid())
                {
                    Entry.RemoveCurrent();
                }
            }
            // The build gun keeps the native clipboard object and passes it back when placing the sample.
            ClipboardMemberships.Add(Settings, {State, State->GetFixtureMembership(*Light).GroupId});
        });

        FactoryPasteHook = SUBSCRIBE_METHOD(AFGPlayerState::PasteFactoryClipboard,
            [this](auto& Scope, AFGPlayerState* PlayerState, UObject* Target)
        {
            TGuardValue<FFactoryPasteContext> Context(FactoryPaste, {PlayerState, Target});
            Scope(PlayerState, Target);
        });

        PasteSettingsHook = SUBSCRIBE_METHOD(IFGFactoryClipboardInterface::Execute_PasteSettings,
            [this](auto& Scope, UObject* Target, UFGFactoryClipboardSettings* Settings, AFGPlayerController* Player)
        {
            AFGBuildableLightSource* Light = Cast<AFGBuildableLightSource>(Target);
            const UFGLightSourceClipboardSettings* LightSettings = Cast<UFGLightSourceClipboardSettings>(Settings);
            if (!Light || !LightSettings)
            {
                return;
            }

            const FLightClipboardMembership* Membership = ClipboardMemberships.Find(Settings);
            if (!Membership && FactoryPaste.PlayerState && FactoryPaste.Target == Light)
            {
                // Manual paste passes a duplicate. The player clipboard still holds the original settings.
                if (UFGFactoryClipboardSettings* Original = FindFactoryClipboardSettings(*FactoryPaste.PlayerState, *Light))
                {
                    Membership = ClipboardMemberships.Find(Original);
                }
            }
            if (!Membership)
            {
                return;
            }
            UWorld* World = Light->GetWorld();
            ALightGroupsProbeState* State = World ? ALightGroupsProbeState::Find(*World) : nullptr;
            if (!State || Membership->State.Get() != State)
            {
                return;
            }

            if (World->GetNetMode() == NM_Client)
            {
                if (ULightGroupsRemoteCallObject* Remote = Player ? Player->GetRemoteCallObjectOfClass<ULightGroupsRemoteCallObject>() : nullptr)
                {
                    Remote->Server_PasteLightSettings(Light, State->GetFixtureMembership(*Light).GroupId,
                        Membership->GroupId, LightSettings->mLightSourceControlData);
                    Scope.Override(true);
                }
                return;
            }

            if (ALightGroupsRuntimeSubsystem* Runtime = FindRuntimeSubsystem(*Light))
            {
                Runtime->AssignCopiedGroup(*Light, Membership->GroupId);
            }
            // Native paste respects the destination's updated controller.
        });

        LightBeginPlayHook = SUBSCRIBE_UOBJECT_METHOD(AFGBuildableLightSource, BeginPlay, [](auto& Scope, AFGBuildableLightSource* Light)
        {
            EnableFixtureConfigure(*Light);
            Scope(Light);
            if (ALightGroupsRuntimeSubsystem* Runtime = FindRuntimeSubsystem(*Light))
            {
                Runtime->QueueFixtureRestore(*Light);
            }
            else if (Light->GetNetMode() == NM_Client && ALightGroupsRuntimeSubsystem::FindControllingGroup(*Light))
            {
                ALightGroupsRuntimeSubsystem::RefreshFixtureColor(*Light);
            }
        });
        PanelBeginPlayHook = SUBSCRIBE_UOBJECT_METHOD_AFTER(AFGBuildableControlPanelHost, BeginPlay, [](AFGBuildableControlPanelHost* Host)
        {
            if (AFGBuildableLightsControlPanel* LightPanel = Cast<AFGBuildableLightsControlPanel>(Host))
            {
                if (ALightGroupsRuntimeSubsystem* Runtime = FindRuntimeSubsystem(*LightPanel))
                {
                    Runtime->TrackPanel(*LightPanel);
                }
            }
        });
        PanelControlDataHook = SUBSCRIBE_METHOD(AFGBuildableLightsControlPanel::SetLightControlData,
            [](auto&, AFGBuildableLightsControlPanel* Panel, FLightSourceControlData)
            {
                RecordPanelApplication(*Panel);
            });
        PanelApplyDataHook = SUBSCRIBE_METHOD(AFGBuildableLightsControlPanel::SetLightDataOnControlledLights,
            [](auto&, AFGBuildableLightsControlPanel* Panel, FLightSourceControlData)
            {
                RecordPanelApplication(*Panel);
            });
        PanelEnabledHook = SUBSCRIBE_METHOD(AFGBuildableLightsControlPanel::SetLightEnabled,
            [](auto&, AFGBuildableLightsControlPanel* Panel, bool bEnabled)
            {
                if (Panel->IsLightEnabled() != bEnabled)
                {
                    RecordPanelApplication(*Panel);
                }
            });
        ControlDataHook = SUBSCRIBE_METHOD(AFGBuildableLightSource::SetLightControlData,
            [](auto& Scope, AFGBuildableLightSource* Light, FLightSourceControlData Data)
        {
            ALightGroupsRuntimeSubsystem* Runtime = FindRuntimeSubsystem(*Light);
            if (Runtime && Runtime->BlocksNativeEdit(*Light))
            {
                Scope.Cancel();
            }
            else
            {
                Scope(Light, Data);
            }
            LightGroups::OnLightChanged.Broadcast(*Light);
        });
        EnabledHook = SUBSCRIBE_METHOD(AFGBuildableLightSource::SetLightEnabled, [](auto& Scope, AFGBuildableLightSource* Light, bool bEnabled)
        {
            ALightGroupsRuntimeSubsystem* Runtime = FindRuntimeSubsystem(*Light);
            if (Runtime && Runtime->BlocksNativeEdit(*Light))
            {
                Scope.Cancel();
            }
            else
            {
                Scope(Light, bEnabled);
            }
            LightGroups::OnLightChanged.Broadcast(*Light);
        });
        if (!IsRunningDedicatedServer())
        {
            PaletteHook = SUBSCRIBE_METHOD(AFGBuildableLightSource::OnLightColorSlotsUpdated,
                [](auto& Scope, AFGBuildableLightSource* Light, const TArray<FLinearColor>& Colors)
            {
                if (const FLightGroupsSavedGroup* Group = ALightGroupsRuntimeSubsystem::FindControllingGroup(*Light))
                {
                    Scope(Light, Group->Palette.ToArray());
                }
                else
                {
                    Scope(Light, Colors);
                }
                LightGroups::OnLightChanged.Broadcast(*Light);
            });
            ControlDataRepHook = SUBSCRIBE_METHOD_AFTER(AFGBuildableLightSource::OnRep_LightControlData,
                [](AFGBuildableLightSource* Light)
            {
                if (ALightGroupsRuntimeSubsystem::FindControllingGroup(*Light))
                {
                    ALightGroupsRuntimeSubsystem::RefreshFixtureColor(*Light);
                }
                LightGroups::OnLightChanged.Broadcast(*Light);
            });
        }
        PaletteLoadedHook = SUBSCRIBE_METHOD_AFTER(IFGSaveInterface::Execute_PostLoadGame,
            [](UObject* Object, int32, int32)
        {
            if (AFGGameState* GameState = Cast<AFGGameState>(Object))
            {
                ALightGroupsProbeState::MarkWorldPaletteLoaded(*GameState);
            }
        });
        UseHook = SUBSCRIBE_UOBJECT_METHOD_AFTER(AFGBuildable, OnUse_Implementation, [](AFGBuildable* Buildable, AFGCharacterPlayer*, const FUseState&)
        {
            if (AFGBuildableLightsControlPanel* LightPanel = Cast<AFGBuildableLightsControlPanel>(Buildable))
            {
                if (ALightGroupsRuntimeSubsystem* Runtime = FindRuntimeSubsystem(*LightPanel))
                {
                    Runtime->TrackPanel(*LightPanel);
                    Runtime->RecheckAssignments();
                }
            }
        });
#endif
    }

    void ShutdownModule() override
    {
        FWorldDelegates::OnWorldInitializedActors.Remove(WorldInitialized);
#if !WITH_EDITOR
        FGameModeEvents::GameModeInitializedEvent.Remove(GameModeInitialized);
        if (CopySettingsHook.IsValid())
        {
            UNSUBSCRIBE_METHOD(IFGFactoryClipboardInterface::Execute_CopySettings, CopySettingsHook);
        }
        if (PasteSettingsHook.IsValid())
        {
            UNSUBSCRIBE_METHOD(IFGFactoryClipboardInterface::Execute_PasteSettings, PasteSettingsHook);
        }
        if (FactoryPasteHook.IsValid())
        {
            UNSUBSCRIBE_METHOD(AFGPlayerState::PasteFactoryClipboard, FactoryPasteHook);
        }
        if (LightBeginPlayHook.IsValid())
        {
            UNSUBSCRIBE_UOBJECT_METHOD(AFGBuildableLightSource, BeginPlay, LightBeginPlayHook);
        }
        if (PanelBeginPlayHook.IsValid())
        {
            UNSUBSCRIBE_UOBJECT_METHOD(AFGBuildableControlPanelHost, BeginPlay, PanelBeginPlayHook);
        }
        if (PaletteLoadedHook.IsValid())
        {
            UNSUBSCRIBE_METHOD(IFGSaveInterface::Execute_PostLoadGame, PaletteLoadedHook);
        }
        if (ControlDataRepHook.IsValid())
        {
            UNSUBSCRIBE_METHOD(AFGBuildableLightSource::OnRep_LightControlData, ControlDataRepHook);
        }
        if (PanelControlDataHook.IsValid())
        {
            UNSUBSCRIBE_METHOD(AFGBuildableLightsControlPanel::SetLightControlData, PanelControlDataHook);
        }
        if (PanelApplyDataHook.IsValid())
        {
            UNSUBSCRIBE_METHOD(AFGBuildableLightsControlPanel::SetLightDataOnControlledLights, PanelApplyDataHook);
        }
        if (PanelEnabledHook.IsValid())
        {
            UNSUBSCRIBE_METHOD(AFGBuildableLightsControlPanel::SetLightEnabled, PanelEnabledHook);
        }
        if (PaletteHook.IsValid())
        {
            UNSUBSCRIBE_METHOD(AFGBuildableLightSource::OnLightColorSlotsUpdated, PaletteHook);
        }
        if (EnabledHook.IsValid())
        {
            UNSUBSCRIBE_METHOD(AFGBuildableLightSource::SetLightEnabled, EnabledHook);
        }
        if (ControlDataHook.IsValid())
        {
            UNSUBSCRIBE_METHOD(AFGBuildableLightSource::SetLightControlData, ControlDataHook);
        }
        if (UseHook.IsValid())
        {
            UNSUBSCRIBE_UOBJECT_METHOD(AFGBuildable, OnUse_Implementation, UseHook);
        }
        if (GEngine && WidgetHook.IsValid())
        {
            if (UWidgetBlueprintHookManager* Manager = GEngine->GetEngineSubsystem<UWidgetBlueprintHookManager>())
            {
                Manager->UnregisterWidgetBlueprintHook(WidgetHook.Get());
            }
        }
        if (EndPlayHook.IsValid())
        {
            UNSUBSCRIBE_UOBJECT_METHOD(AFGBuildableLightSource, EndPlay, EndPlayHook);
        }
#endif
    }

private:
    void InstallWidgetHook()
    {
        if (!GEngine || WidgetHook.IsValid())
        {
            return;
        }
        if (UWidgetBlueprintHookManager* Manager = GEngine->GetEngineSubsystem<UWidgetBlueprintHookManager>())
        {
            UWidgetBlueprintHookData* Hook = NewObject<UWidgetBlueprintHookData>(Manager);
            Hook->WidgetClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(VanillaLightWindow));
            Hook->NewWidgetClass = ULightGroupsProbeWidget::StaticClass();
            Hook->NewWidgetName = TEXT("LightGroupsProbe");
            Hook->ParentWidgetType = EWidgetBlueprintHookParentType::Indirect_Child;
            Hook->ParentWidgetName = TEXT("mCopyPasteButtons");
            Manager->RegisterWidgetBlueprintHook(Hook);
            WidgetHook = Hook;
        }
    }

    FDelegateHandle WorldInitialized;
    FDelegateHandle GameModeInitialized;
    static void QueueFixturePoolRefresh(AFGBuildableLightSource& RemovedLight)
    {
        UWorld* World = RemovedLight.GetWorld();
        if (!World || World->bIsTearingDown || World->GetNetMode() == NM_DedicatedServer)
        {
            return;
        }
        ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*World);
        if (!State || State->FixturePoolRefreshTimer.IsValid())
        {
            return;
        }

        // The pool can lose projected light while the fixture still has the correct mesh tint.
        // Refresh once after the removal batch so equal colors do not bypass the pool update.
        State->FixturePoolRefreshTimer = World->GetTimerManager().SetTimerForNextTick(
            FTimerDelegate::CreateWeakLambda(State, [State]
        {
            State->FixturePoolRefreshTimer.Invalidate();
            UWorld* CurrentWorld = State->GetWorld();
            if (!CurrentWorld || CurrentWorld->bIsTearingDown)
            {
                return;
            }
            const bool bRemoteClient = CurrentWorld->GetNetMode() == NM_Client;
            const auto Refresh = [bRemoteClient](AFGBuildableLightSource* Light)
            {
                if (!Light || Light->IsActorBeingDestroyed() || Light->GetIsDismantled() || !Light->HasActorBegunPlay()
                    || !Light->HasPower() || !Light->ShouldLightBeOn())
                {
                    return;
                }
                const FLightGroupsSavedGroup* Group = ALightGroupsRuntimeSubsystem::FindControllingGroup(*Light);
                if (Group)
                {
                    const int32 Slot = Light->GetLightControlData().ColorSlotIndex;
                    if (!FLightGroupsPalette::IsValidSlot(Slot))
                    {
                        return;
                    }
                    if (!Light->GetCurrentLightColor().Equals(Group->Palette[Slot]))
                    {
                        ALightGroupsRuntimeSubsystem::RefreshFixtureColor(*Light);
                        return;
                    }
                }
                else if (!bRemoteClient)
                {
                    return;
                }

                // Keep the fixture's current control data and reapply its local projection.
                Light->UpdateMeshDataAndHandles();
            };

            if (bRemoteClient)
            {
                // Unassigned lights do not appear in the replicated group membership map.
                for (TActorIterator<AFGBuildableLightSource> Light(CurrentWorld); Light; ++Light)
                {
                    Refresh(*Light);
                }
            }
            else
            {
                for (const auto& Entry : State->LoadedMembers)
                {
                    Refresh(Entry.Value.Get());
                }
            }
        }));
    }

    FDelegateHandle EndPlayHook;
    FDelegateHandle CopySettingsHook;
    FDelegateHandle FactoryPasteHook;
    FDelegateHandle PasteSettingsHook;
    FDelegateHandle LightBeginPlayHook;
    FDelegateHandle PanelBeginPlayHook;
    FDelegateHandle PanelControlDataHook;
    FDelegateHandle PanelApplyDataHook;
    FDelegateHandle PanelEnabledHook;
    FDelegateHandle ControlDataHook;
    FDelegateHandle EnabledHook;
    FDelegateHandle PaletteHook;
    FDelegateHandle PaletteLoadedHook;
    FDelegateHandle ControlDataRepHook;
    FDelegateHandle UseHook;
    TMap<TWeakObjectPtr<UFGFactoryClipboardSettings>, FLightClipboardMembership> ClipboardMemberships;
    FFactoryPasteContext FactoryPaste;
    TWeakObjectPtr<UWidgetBlueprintHookData> WidgetHook;
};

LightGroups::FOnLightChanged LightGroups::OnLightChanged;

IMPLEMENT_MODULE(FLightGroupsModule, LightGroups)
