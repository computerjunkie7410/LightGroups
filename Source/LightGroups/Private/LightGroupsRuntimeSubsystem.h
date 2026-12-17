#pragma once

#include "Subsystem/ModSubsystem.h"
#include "LightGroupsProbeState.h"
#include "LightGroupsRuntimeSubsystem.generated.h"

class AFGBuildableLightsControlPanel;
class AFGBuildableLightSource;
class FVariant;

DECLARE_LOG_CATEGORY_EXTERN(LogLightGroups, Display, All);

namespace LightGroups
{
    DECLARE_MULTICAST_DELEGATE_OneParam(FOnLightChanged, const AFGBuildableLightSource&);
    extern FOnLightChanged OnLightChanged;
}

UCLASS()
class ALightGroupsRuntimeSubsystem : public AModSubsystem
{
    GENERATED_BODY()

public:
    ALightGroupsRuntimeSubsystem();
    static ALightGroupsRuntimeSubsystem* Find(UWorld& World);
    static const FLightGroupsSavedGroup* FindControllingGroup(AFGBuildableLightSource& Light);
    static void RefreshFixtureColor(AFGBuildableLightSource& Light);
    void QueueMembershipRestore();
    void TrackPanel(AFGBuildableLightsControlPanel& LightPanel);
    void RecordPanelApplication(AFGBuildableLightsControlPanel& LightPanel);
    void QueueFixtureRestore(AFGBuildableLightSource& Light);
    void RecheckAssignments();
    void ForgetLight(AFGBuildableLightSource& Light, EEndPlayReason::Type Reason);
    bool BlocksNativeEdit(AFGBuildableLightSource& Light) const;
    const TMap<int32, FLightGroupsSavedGroup>& GetGroups() const;
    bool AssignGroup(AFGBuildableLightSource& Light, int32 GroupId);
    void AssignCopiedGroup(AFGBuildableLightSource& Light, int32 GroupId);
    bool SaveGroup(int32& GroupId, FLightGroupsSavedGroup Group, FText& Error);
    bool DeleteGroup(int32 GroupId);
    FText GetControllingGroupName(AFGBuildableLightSource& Light) const;

protected:
    void BeginPlay() override;

private:
    using FMember = FLightGroupsSavedMembership;

    UFUNCTION()
    void OnCoverageChanged();

    UFUNCTION()
    void OnPanelEnded(AActor* Actor, EEndPlayReason::Type Reason);

    void RestoreLoadedMemberships();
    int32 GetAssignedGroup(AFGBuildableLightSource& Light) const;
    FString DescribeAssignment(AFGBuildableLightSource& Light) const;
    void Reconcile(AFGBuildableLightSource& Light, FMember& Member);
    void OnControlPriorityChanged(FString SettingId, FVariant Value);
    void RestoreFixtureMembership(AFGBuildableLightSource& Light);
    static void ApplyPanel(AFGBuildableLightSource& Light, AFGBuildableLightsControlPanel& LightPanel);

    TMap<TWeakObjectPtr<AFGBuildableLightsControlPanel>, uint64> KnownPanels;
    uint64 PanelApplicationSequence = 0;
    TMap<TWeakObjectPtr<AFGBuildableLightSource>, FMember> Members;
    TWeakObjectPtr<AFGBuildableLightSource> ApplyingLight;
    bool bPanelPriority = false;
    bool bReadyToRestoreFixtures = false;
};
