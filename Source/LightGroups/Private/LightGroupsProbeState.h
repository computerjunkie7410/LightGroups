#pragma once

#include "FGSaveInterface.h"
#include "Subsystem/ModSubsystem.h"
#include "LightGroupsProbeState.generated.h"

class AFGBuildableLightSource;
class AFGGameState;

UENUM()
enum class ELightGroupsProbeGroup : uint8 { None, A, B };

USTRUCT()
struct FLightGroupsPalette
{
    GENERATED_BODY()

    static constexpr int32 NumSlots = 7;
    static bool IsValidSlot(int32 Slot) { return Slot >= 0 && Slot < NumSlots; }
    static FLightGroupsPalette FactoryDefaults();
    FLinearColor& operator[](int32 Slot);
    const FLinearColor& operator[](int32 Slot) const;
    TArray<FLinearColor> ToArray() const;

    UPROPERTY(SaveGame)
    FLinearColor Slot0 = FLinearColor::White;
    UPROPERTY(SaveGame)
    FLinearColor Slot1 = FLinearColor::White;
    UPROPERTY(SaveGame)
    FLinearColor Slot2 = FLinearColor::White;
    UPROPERTY(SaveGame)
    FLinearColor Slot3 = FLinearColor::White;
    UPROPERTY(SaveGame)
    FLinearColor Slot4 = FLinearColor::White;
    UPROPERTY(SaveGame)
    FLinearColor Slot5 = FLinearColor::White;
    UPROPERTY(SaveGame)
    FLinearColor Slot6 = FLinearColor::White;
};

USTRUCT()
struct FLightGroupsSavedGroup
{
    GENERATED_BODY()

    static constexpr int32 MaxNameLength = 24;
    static constexpr float MinIntensity = 0.10f;
    static constexpr float MaxIntensity = 1.f;

    bool HasSameSelectedColor(const FLightGroupsSavedGroup& Other) const
    {
        return Preset == Other.Preset && Palette[Preset] == Other.Palette[Preset];
    }

    UPROPERTY(SaveGame)
    FString Name;
    // Saves from before preset selection store the group color here.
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

    UPROPERTY(SaveGame)
    FLightGroupsPalette Palette;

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
    static void MarkWorldPaletteLoaded(AFGGameState& GameState);
    const FLightGroupsSavedGroup* FindControllingGroup(const AFGBuildableLightSource& Fixture) const;
    void BeginPlay() override;
    void EndPlay(const EEndPlayReason::Type Reason) override;
    static TMulticastDelegate<void(UWorld&)> OnRemoteStateChanged;
    void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    void PublishRemoteState();
    bool HasRemoteState() const { return RemoteState.bReady; }
    bool CanEditSavedState() const;
    const TMap<FString, FLightGroupsSavedMembership>& GetMemberships() const { return Memberships; }
    FLightGroupsSavedMembership GetFixtureMembership(const AFGBuildableLightSource& Fixture) const;
    int32 CountAssignedLights(int32 GroupId) const;
    void SetMembership(AFGBuildableLightSource& Fixture, const FLightGroupsSavedMembership& Membership);
    void ForgetFixture(const AFGBuildableLightSource& Fixture);
    const TMap<int32, FLightGroupsSavedGroup>& GetGroups() const { return Groups; }
    static const TMap<int32, FLightGroupsSavedGroup>& DefaultGroups();
    bool SaveGroup(int32& GroupId, FLightGroupsSavedGroup Group, FText& Error);
    bool DeleteGroup(int32 GroupId);

    bool ShouldSave_Implementation() const override;
    bool NeedTransform_Implementation() override { return false; }
    void GatherDependencies_Implementation(TArray<UObject*>&) override {}
    void PreSaveGame_Implementation(int32 SaveVersion, int32 GameVersion) override;
    void PostLoadGame_Implementation(int32 SaveVersion, int32 GameVersion) override;

private:
    friend class FLightGroupsModule;

    FTimerHandle FixturePoolRefreshTimer;
    static constexpr int32 CurrentSchemaVersion = 3;
    UFUNCTION()
    void TryMigratePalette();
    void QueueRemoteStateUpdate();
    UFUNCTION()
    void OnRep_RemoteState();
    bool bRemoteUpdateQueued = false;
    bool bLoadedSavedState = false;
    bool bMigrationBlocked = false;
    TMap<TWeakObjectPtr<AFGBuildableLightSource>, FLightGroupsSavedMembership> RemoteMembers;
    TMap<FString, TWeakObjectPtr<AFGBuildableLightSource>> LoadedMembers;

    UPROPERTY(ReplicatedUsing = OnRep_RemoteState)
    FLightGroupsReplicatedState RemoteState;

    UPROPERTY(SaveGame)
    // Older saves can omit a schema value that matches their class default.
    int32 SchemaVersion = 2;

    UPROPERTY(SaveGame)
    TMap<FString, FLightGroupsSavedMembership> Memberships;

    UPROPERTY(SaveGame)
    TMap<int32, FLightGroupsSavedGroup> Groups;

    UPROPERTY(SaveGame)
    int32 NextGroupId = 3;
};
