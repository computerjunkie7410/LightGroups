#pragma once

#include "Command/ChatCommandInstance.h"
#include "LightGroupsProbeState.h"
#include "LightGroupsProbeCommand.generated.h"

class AFGBuildableLightsControlPanel;
class AFGBuildableLightSource;

DECLARE_LOG_CATEGORY_EXTERN(LogLightGroupsProbe, Display, All);

namespace LightGroupsProbe
{
    DECLARE_MULTICAST_DELEGATE_OneParam(FOnLightChanged, const AFGBuildableLightSource&);
    extern FOnLightChanged OnLightChanged;
}

UCLASS()
class ALightGroupsProbeCommand : public AChatCommandInstance
{
    GENERATED_BODY()

public:
    ALightGroupsProbeCommand();
    static ALightGroupsProbeCommand* Find(UWorld& World);
    EExecutionStatus ExecuteCommand_Implementation(UCommandSender* Sender, const TArray<FString>& Arguments,
        const FString& Label) override;
    void TrackPanel(AFGBuildableLightsControlPanel& LightPanel);
    void RestoreLoadedMemberships();
    void QueueFixtureRestore(AFGBuildableLightSource& Light);
    void RecheckAssignments();
    void ForgetLight(AFGBuildableLightSource& Light, EEndPlayReason::Type Reason);
    bool BlocksNativeEdit(AFGBuildableLightSource& Light) const;
    bool IsPanelPriority() const;
    int32 GetAssignedGroup(AFGBuildableLightSource& Light) const;
    const TMap<int32, FLightGroupsSavedGroup>& GetGroups() const;
    bool AssignGroup(AFGBuildableLightSource& Light, int32 GroupId);
    bool SaveGroup(int32& GroupId, FLightGroupsSavedGroup Group, FText& Error);
    int32 CountAssignedLights(int32 GroupId) const;
    bool DeleteGroup(int32 GroupId);
    FText GetControllingGroupName(AFGBuildableLightSource& Light) const;
    FString DescribeAssignment(AFGBuildableLightSource& Light) const;

private:
    using FMember = FLightGroupsSavedMembership;

    EExecutionStatus ExecuteOnTarget(const FString& Operation, AActor* Target, TFunctionRef<void(const FString&)> Reply);

    UFUNCTION()
    void OnCoverageChanged();

    UFUNCTION()
    void OnPanelEnded(AActor* Actor, EEndPlayReason::Type Reason);

    void Reconcile(AFGBuildableLightSource& Light, FMember& Member);
    void OnControlPriorityChanged(FString SettingId, FVariant Value);
    void RestoreFixtureMembership(AFGBuildableLightSource& Light);
    static void ApplyPanel(AFGBuildableLightSource& Light, AFGBuildableLightsControlPanel& LightPanel);

    TWeakObjectPtr<AFGBuildableLightsControlPanel> Panel;
    TSet<TWeakObjectPtr<AFGBuildableLightsControlPanel>> KnownPanels;
    TSet<TWeakObjectPtr<AFGBuildableLightSource>> InspectedLights;
    TMap<TWeakObjectPtr<AFGBuildableLightSource>, FMember> Members;
    TWeakObjectPtr<AFGBuildableLightSource> ApplyingLight;
    bool bSessionPanelPriority = true;
};
