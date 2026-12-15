#pragma once

#include "FGSaveInterface.h"
#include "Subsystem/ModSubsystem.h"
#include "LightGroupsProbeState.generated.h"

class AFGBuildableLightSource;

UENUM()
enum class ELightGroupsProbeGroup : uint8 { None, A, B };

USTRUCT()
struct FLightGroupsSavedGroup
{
    GENERATED_BODY()

    static constexpr int32 MaxNameLength = 24;
    static constexpr float MinIntensity = 0.10f;
    static constexpr float MaxIntensity = 1.f;

    UPROPERTY(SaveGame)
    FString Name;
    // Retain the serialized field name for saves created before groups required a live preset.
    UPROPERTY(SaveGame)
    FLinearColor Color = FLinearColor::White;
    UPROPERTY(SaveGame)
    int32 Preset = INDEX_NONE;
    UPROPERTY(SaveGame)
    float Intensity = 1.f;
    UPROPERTY(SaveGame)
    bool bEnabled = true;
    UPROPERTY(SaveGame)
    bool bNightOnly = false;

    // Edits are compared within the current server session.
    UPROPERTY()
    int64 Revision = 0;
};

USTRUCT()
struct FLightGroupsSavedMembership
{
    GENERATED_BODY()

    UPROPERTY(SaveGame)
    ELightGroupsProbeGroup Group = ELightGroupsProbeGroup::None;

    UPROPERTY(SaveGame)
    int32 GroupId = 0;

    UPROPERTY(SaveGame)
    bool bGroupApplied = false;
};

USTRUCT()
struct FLightGroupsReplicatedGroup
{
    GENERATED_BODY()

    UPROPERTY()
    int32 Id = 0;
    UPROPERTY()
    FLightGroupsSavedGroup Settings;
    UPROPERTY()
    int32 MemberCount = 0;
};

USTRUCT()
struct FLightGroupsReplicatedMembership
{
    GENERATED_BODY()

    UPROPERTY()
    TObjectPtr<AFGBuildableLightSource> Fixture;
    UPROPERTY()
    int32 GroupId = 0;
    UPROPERTY()
    bool bGroupApplied = false;
};

USTRUCT()
struct FLightGroupsReplicatedState
{
    GENERATED_BODY()

    UPROPERTY()
    TArray<FLightGroupsReplicatedGroup> Groups;
    UPROPERTY()
    TArray<FLightGroupsReplicatedMembership> Memberships;
    UPROPERTY()
    bool bReady = false;
};

UCLASS()
class ALightGroupsProbeState : public AModSubsystem, public IFGSaveInterface
{
    GENERATED_BODY()

public:
    ALightGroupsProbeState();
    static ALightGroupsProbeState* Find(UWorld& World);
    static TMulticastDelegate<void(UWorld&)> OnRemoteStateChanged;
    void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    void PublishRemoteState();
    bool HasRemoteState() const { return RemoteState.bReady; }
    bool CanEditSavedState() const;
    bool IsPanelPriority() const { return bPanelPriority; }
    void SetPanelPriority(bool bNewPanelPriority);
    const TMap<FString, FLightGroupsSavedMembership>& GetMemberships() const { return Memberships; }
    FLightGroupsSavedMembership GetFixtureMembership(const AFGBuildableLightSource& Fixture) const;
    int32 CountAssignedLights(int32 GroupId) const;
    void SetMembership(AFGBuildableLightSource& Fixture, const FLightGroupsSavedMembership& Membership);
    void ForgetFixture(const AFGBuildableLightSource& Fixture);
    const TMap<int32, FLightGroupsSavedGroup>& GetGroups();
    static const TMap<int32, FLightGroupsSavedGroup>& DefaultGroups();
    bool SaveGroup(int32& GroupId, FLightGroupsSavedGroup Group, FText& Error);
    bool DeleteGroup(int32 GroupId);

    bool ShouldSave_Implementation() const override;
    bool NeedTransform_Implementation() override { return false; }
    void GatherDependencies_Implementation(TArray<UObject*>&) override {}
    void PreSaveGame_Implementation(int32 SaveVersion, int32 GameVersion) override;
    void PostLoadGame_Implementation(int32 SaveVersion, int32 GameVersion) override;

private:
    static constexpr int32 CurrentSchemaVersion = 2;
    void MigrateLegacyPresets();
    void QueueRemoteStateUpdate();
    UFUNCTION()
    void OnRep_RemoteState();
    bool bRemoteUpdateQueued = false;
    bool bLegacyPresetsPending = false;
    TMap<FString, TWeakObjectPtr<AFGBuildableLightSource>> LoadedMembers;

    UPROPERTY(ReplicatedUsing = OnRep_RemoteState)
    FLightGroupsReplicatedState RemoteState;

    UPROPERTY(SaveGame)
    int32 SchemaVersion = CurrentSchemaVersion;

    UPROPERTY(SaveGame)
    bool bPanelPriority = true;

    UPROPERTY(SaveGame)
    TMap<FString, FLightGroupsSavedMembership> Memberships;

    UPROPERTY(SaveGame)
    TMap<int32, FLightGroupsSavedGroup> Groups;

    UPROPERTY(SaveGame)
    int32 NextGroupId = 3;
};
