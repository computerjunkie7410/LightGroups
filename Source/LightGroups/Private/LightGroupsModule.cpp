#include "LightGroupsProbeCommand.h"
#include "LightGroupsProbeWidget.h"

#include "Buildables/FGBuildableLightsControlPanel.h"
#include "Command/ChatCommandLibrary.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "FGHUD.h"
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

    ALightGroupsProbeCommand* FindStandaloneProbe(const AActor& Actor)
    {
        UWorld* World = Actor.GetWorld();
        return World && World->GetNetMode() == NM_Standalone ? ALightGroupsProbeCommand::Find(*World) : nullptr;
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
        if (!World || !World->IsGameWorld() || World->GetNetMode() != NM_Standalone || Light.GetIsDismantled())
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
        if (IsRunningDedicatedServer())
        {
            return;
        }

        WorldInitialized = FWorldDelegates::OnWorldInitializedActors.AddLambda([this](const UWorld::FActorsInitializedParams& Params)
        {
            if (Params.World->GetNetMode() != NM_Standalone)
            {
                return;
            }

            USubsystemActorManager* Subsystems = Params.World->GetSubsystem<USubsystemActorManager>();
            AChatCommandSubsystem* Commands = Subsystems ? Subsystems->GetSubsystemActor<AChatCommandSubsystem>() : nullptr;
            if (Commands)
            {
                Subsystems->RegisterSubsystemActor(ALightGroupsProbeState::StaticClass());
                Commands->RegisterCommand(TEXT("LightGroups"), ALightGroupsProbeCommand::StaticClass());
                if (ALightGroupsProbeCommand* Probe = FindStandaloneProbe(*Commands))
                {
                    // Wait for fixture and panel BeginPlay before resolving the saved assignments.
                    Params.World->GetTimerManager().SetTimerForNextTick(Probe, &ALightGroupsProbeCommand::RestoreLoadedMemberships);
                }
            }
            InstallWidgetHook();
        });

        EndPlayHook = SUBSCRIBE_UOBJECT_METHOD_AFTER(AFGBuildableLightSource, EndPlay, [](AFGBuildableLightSource* Light, EEndPlayReason::Type Reason)
        {
            if (ALightGroupsProbeCommand* Probe = FindStandaloneProbe(*Light))
            {
                Probe->ForgetLight(*Light, Reason);
            }
        });

        LightBeginPlayHook = SUBSCRIBE_UOBJECT_METHOD(AFGBuildableLightSource, BeginPlay, [](auto& Scope, AFGBuildableLightSource* Light)
        {
            EnableFixtureConfigure(*Light);
            Scope(Light);
            if (ALightGroupsProbeCommand* Probe = FindStandaloneProbe(*Light))
            {
                Probe->QueueFixtureRestore(*Light);
            }
        });
        PanelBeginPlayHook = SUBSCRIBE_UOBJECT_METHOD_AFTER(AFGBuildableControlPanelHost, BeginPlay, [](AFGBuildableControlPanelHost* Host)
        {
            if (AFGBuildableLightsControlPanel* LightPanel = Cast<AFGBuildableLightsControlPanel>(Host))
            {
                if (ALightGroupsProbeCommand* Probe = FindStandaloneProbe(*LightPanel))
                {
                    Probe->TrackPanel(*LightPanel);
                }
            }
        });
        ControlDataHook = SUBSCRIBE_METHOD(AFGBuildableLightSource::SetLightControlData,
            [](auto& Scope, AFGBuildableLightSource* Light, FLightSourceControlData Data)
        {
            ALightGroupsProbeCommand* Probe = FindStandaloneProbe(*Light);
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
            ALightGroupsProbeCommand* Probe = FindStandaloneProbe(*Light);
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
        PaletteHook = SUBSCRIBE_METHOD_AFTER(AFGBuildableLightSource::OnLightColorSlotsUpdated,
            [](AFGBuildableLightSource* Light, const TArray<FLinearColor>&)
        {
            LightGroupsProbe::OnLightChanged.Broadcast(*Light);
        });
        RequestWindowHook = SUBSCRIBE_METHOD_AFTER(AFGHUD::RequestInteractWidget,
            [](UFGInteractWidget* Window, AFGHUD* Hud, TSubclassOf<UFGInteractWidget> WidgetClass, UObject* Target)
        {
            if (Hud->GetWorld() && Hud->GetWorld()->GetNetMode() == NM_Standalone
                && (Cast<AFGBuildableLightSource>(Target) || Cast<AFGBuildableLightsControlPanel>(Target)))
            {
                UE_LOG(LogLightGroupsProbe, Display, TEXT("Configure HUD request for %s on %s returned %s"),
                    *GetNameSafe(WidgetClass.Get()), *Target->GetName(), *GetNameSafe(Window));
            }
        });
        UseHook = SUBSCRIBE_UOBJECT_METHOD_AFTER(AFGBuildable, OnUse_Implementation, [](AFGBuildable* Buildable, AFGCharacterPlayer*, const FUseState&)
        {
            if (FindStandaloneProbe(*Buildable) && (Buildable->IsA<AFGBuildableLightSource>() || Buildable->IsA<AFGBuildableLightsControlPanel>()))
            {
                UE_LOG(LogLightGroupsProbe, Display, TEXT("Configure native use completed for %s"), *Buildable->GetName());
            }
            if (AFGBuildableLightsControlPanel* LightPanel = Cast<AFGBuildableLightsControlPanel>(Buildable))
            {
                if (ALightGroupsProbeCommand* Probe = FindStandaloneProbe(*LightPanel))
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
    FDelegateHandle EndPlayHook;
    FDelegateHandle LightBeginPlayHook;
    FDelegateHandle PanelBeginPlayHook;
    FDelegateHandle ControlDataHook;
    FDelegateHandle EnabledHook;
    FDelegateHandle PaletteHook;
    FDelegateHandle UseHook;
    FDelegateHandle RequestWindowHook;
    TWeakObjectPtr<UWidgetBlueprintHookData> WidgetHook;
};

LightGroupsProbe::FOnLightChanged LightGroupsProbe::OnLightChanged;

IMPLEMENT_MODULE(FLightGroupsModule, LightGroups)
