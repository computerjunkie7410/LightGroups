#pragma once

#include "Buildables/FGBuildableLightSource.h"
#include "FGRemoteCallObject.h"
#include "LightGroupsProbeState.h"
#include "LightGroupsRemoteCallObject.generated.h"

class ALightGroupsRuntimeSubsystem;

UCLASS()
class ULightGroupsRemoteCallObject : public UFGRemoteCallObject
{
    GENERATED_BODY()

public:
    void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    UFUNCTION(Server, Reliable)
    void Server_AssignGroup(AFGBuildableLightSource* Fixture, int32 ExpectedGroupId, int32 GroupId);

    UFUNCTION(Server, Reliable)
    void Server_PasteLightSettings(AFGBuildableLightSource* Fixture, int32 ExpectedGroupId, int32 GroupId,
        FLightSourceControlData ControlData);

    UFUNCTION(Server, Reliable)
    void Server_SaveGroup(int64 RequestId, int32 GroupId, const FLightGroupsSavedGroup& Draft);
    UFUNCTION(Server, Reliable)
    void Server_DeleteGroup(int64 RequestId, int32 GroupId, int64 ExpectedRevision, int32 ExpectedCount);
    UFUNCTION(Server, Reliable)
    void Server_SetPreset(int64 RequestId, int32 Slot, FLinearColor ExpectedColor, FLinearColor Color);

    int64 NextRequestId() { return ++LastIssuedRequestId; }
    TMulticastDelegate<void(int64, int32, const FLightGroupsSavedGroup&, const FText&)> OnGroupOperationFinished;

private:
    ALightGroupsRuntimeSubsystem* GetFixtureAssignmentRuntime(AFGBuildableLightSource* Fixture, int32 ExpectedGroupId);
    ALightGroupsProbeState* GetEditableState() const;
    UFUNCTION(Client, Reliable)
    void Client_GroupOperationFinished(int64 CompletedId, int32 GroupId, const FLightGroupsSavedGroup& Group, const FText& Error);
    UFUNCTION(Client, Reliable)
    void Client_AssignmentRejected(const FText& Reason);

    int64 LastIssuedRequestId = 0;
    // The game requires a replicated field to register the RCO on the connection.
    UPROPERTY(Replicated)
    bool bReplicated = false;
};
