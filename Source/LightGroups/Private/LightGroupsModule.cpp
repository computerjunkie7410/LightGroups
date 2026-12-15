#include "LightGroupsProbeCommand.h"
#include "LightGroupsProbeWidget.h"
#include "LightGroupsRemoteCallObject.h"

#include "Buildables/FGBuildableLightsControlPanel.h"
#include "Command/ChatCommandLibrary.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "FGFactoryClipboard.h"
#include "FGGameMode.h"
#include "FGHUD.h"
#include "FGPlayerController.h"
#include "ModLoading/PluginModuleLoader.h"
#include "Modules/ModuleManager.h"
#include "Patching/NativeHookManager.h"
#include "Patching/WidgetBlueprintHookManager.h"
#include "Subsystem/SubsystemActorManager.h"
#include "TimerManager.h"
#include "UI/FGInteractWidget.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY(LogLightGroupsProbe);

namespace
{
    const TCHAR* const VanillaLightWindow = TEXT("/Game/FactoryGame/Buildable/Factory/LightsControlPanel/UI/BPW_LightsControlPanel.BPW_LightsControlPanel_C");

    ALightGroupsProbeCommand* FindAuthorityProbe(const AActor& Actor)
    {
        UWorld* World = Actor.GetWorld();
        return World && World->GetNetMode() != NM_Client ? ALightGroupsProbeCommand::Find(*World) : nullptr;
    }

    struct FLightClipboardMembership
    {
        TWeakObjectPtr<ALightGroupsProbeState> State;
        int32 GroupId = 0;
    };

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
            UE_LOG(LogLightGroupsProbe, Warning, TEXT("Configure interaction fields are unavailable for %s"), *Light.GetName());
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
                if (World.GetNetMode() != NM_Client)
                {
                    if (AChatCommandSubsystem* Commands = Subsystems->GetSubsystemActor<AChatCommandSubsystem>())
                    {
                        Commands->RegisterCommand(TEXT("LightGroups"), ALightGroupsProbeCommand::StaticClass());
                        if (ALightGroupsProbeCommand* Probe = ALightGroupsProbeCommand::Find(World))
                        {
                            // Let the fixtures and panels finish BeginPlay before restoring saved assignments.
                            World.GetTimerManager().SetTimerForNextTick(Probe, &ALightGroupsProbeCommand::RestoreLoadedMemberships);
                        }
                    }
                }
            }
        });

        EndPlayHook = SUBSCRIBE_UOBJECT_METHOD_AFTER(AFGBuildableLightSource, EndPlay, [](AFGBuildableLightSource* Light, EEndPlayReason::Type Reason)
        {
            if (ALightGroupsProbeCommand* Probe = FindAuthorityProbe(*Light))
            {
                Probe->ForgetLight(*Light, Reason);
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

        PasteSettingsHook = SUBSCRIBE_METHOD(IFGFactoryClipboardInterface::Execute_PasteSettings,
            [this](auto& Scope, UObject* Target, UFGFactoryClipboardSettings* Settings, AFGPlayerController* Player)
        {
            const FLightClipboardMembership* Membership = ClipboardMemberships.Find(Settings);
            if (!Membership)
            {
                return;
            }
            AFGBuildableLightSource* Light = Cast<AFGBuildableLightSource>(Target);
            const UFGLightSourceClipboardSettings* LightSettings = Cast<UFGLightSourceClipboardSettings>(Settings);
            UWorld* World = Light ? Light->GetWorld() : nullptr;
            ALightGroupsProbeState* State = LightSettings && World ? ALightGroupsProbeState::Find(*World) : nullptr;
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

            if (ALightGroupsProbeCommand* Probe = FindAuthorityProbe(*Light))
            {
                Probe->AssignCopiedGroup(*Light, Membership->GroupId);
            }
            // Native paste respects the destination's updated controller.
        });

        LightBeginPlayHook = SUBSCRIBE_UOBJECT_METHOD(AFGBuildableLightSource, BeginPlay, [](auto& Scope, AFGBuildableLightSource* Light)
        {
            EnableFixtureConfigure(*Light);
            Scope(Light);
            if (ALightGroupsProbeCommand* Probe = FindAuthorityProbe(*Light))
            {
                Probe->QueueFixtureRestore(*Light);
            }
        });
        PanelBeginPlayHook = SUBSCRIBE_UOBJECT_METHOD_AFTER(AFGBuildableControlPanelHost, BeginPlay, [](AFGBuildableControlPanelHost* Host)
        {
            if (AFGBuildableLightsControlPanel* LightPanel = Cast<AFGBuildableLightsControlPanel>(Host))
            {
                if (ALightGroupsProbeCommand* Probe = FindAuthorityProbe(*LightPanel))
                {
                    Probe->TrackPanel(*LightPanel);
                }
            }
        });
        ControlDataHook = SUBSCRIBE_METHOD(AFGBuildableLightSource::SetLightControlData,
            [](auto& Scope, AFGBuildableLightSource* Light, FLightSourceControlData Data)
        {
            ALightGroupsProbeCommand* Probe = FindAuthorityProbe(*Light);
            if (Probe && Probe->BlocksNativeEdit(*Light))
            {
                Scope.Cancel();
            }
            else
            {
                Scope(Light, Data);
            }
            LightGroupsProbe::OnLightChanged.Broadcast(*Light);
        });
        EnabledHook = SUBSCRIBE_METHOD(AFGBuildableLightSource::SetLightEnabled, [](auto& Scope, AFGBuildableLightSource* Light, bool bEnabled)
        {
            ALightGroupsProbeCommand* Probe = FindAuthorityProbe(*Light);
            if (Probe && Probe->BlocksNativeEdit(*Light))
            {
                Scope.Cancel();
            }
            else
            {
                Scope(Light, bEnabled);
            }
            LightGroupsProbe::OnLightChanged.Broadcast(*Light);
        });
        if (!IsRunningDedicatedServer())
        {
            PaletteHook = SUBSCRIBE_METHOD_AFTER(AFGBuildableLightSource::OnLightColorSlotsUpdated,
                [](AFGBuildableLightSource* Light, const TArray<FLinearColor>&)
            {
                LightGroupsProbe::OnLightChanged.Broadcast(*Light);
            });
            RequestWindowHook = SUBSCRIBE_METHOD_AFTER(AFGHUD::RequestInteractWidget,
                [](UFGInteractWidget* Window, AFGHUD* Hud, TSubclassOf<UFGInteractWidget> WidgetClass, UObject* Target)
            {
                if (Hud->GetWorld() && (Cast<AFGBuildableLightSource>(Target) || Cast<AFGBuildableLightsControlPanel>(Target)))
                {
                    UE_LOG(LogLightGroupsProbe, Display, TEXT("Configure HUD request for %s on %s returned %s"),
                        *GetNameSafe(WidgetClass.Get()), *Target->GetName(), *GetNameSafe(Window));
                }
            });
        }
        UseHook = SUBSCRIBE_UOBJECT_METHOD_AFTER(AFGBuildable, OnUse_Implementation, [](AFGBuildable* Buildable, AFGCharacterPlayer*, const FUseState&)
        {
            if (AFGBuildableLightsControlPanel* LightPanel = Cast<AFGBuildableLightsControlPanel>(Buildable))
            {
                if (ALightGroupsProbeCommand* Probe = FindAuthorityProbe(*LightPanel))
                {
                    Probe->TrackPanel(*LightPanel);
                    Probe->RecheckAssignments();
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
        if (LightBeginPlayHook.IsValid())
        {
            UNSUBSCRIBE_UOBJECT_METHOD(AFGBuildableLightSource, BeginPlay, LightBeginPlayHook);
        }
        if (PanelBeginPlayHook.IsValid())
        {
            UNSUBSCRIBE_UOBJECT_METHOD(AFGBuildableControlPanelHost, BeginPlay, PanelBeginPlayHook);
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
        if (RequestWindowHook.IsValid())
        {
            UNSUBSCRIBE_METHOD(AFGHUD::RequestInteractWidget, RequestWindowHook);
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
    FDelegateHandle EndPlayHook;
    FDelegateHandle CopySettingsHook;
    FDelegateHandle PasteSettingsHook;
    FDelegateHandle LightBeginPlayHook;
    FDelegateHandle PanelBeginPlayHook;
    FDelegateHandle ControlDataHook;
    FDelegateHandle EnabledHook;
    FDelegateHandle PaletteHook;
    FDelegateHandle UseHook;
    FDelegateHandle RequestWindowHook;
    TMap<TWeakObjectPtr<UFGFactoryClipboardSettings>, FLightClipboardMembership> ClipboardMemberships;
    TWeakObjectPtr<UWidgetBlueprintHookData> WidgetHook;
};

LightGroupsProbe::FOnLightChanged LightGroupsProbe::OnLightChanged;

IMPLEMENT_MODULE(FLightGroupsModule, LightGroups)
