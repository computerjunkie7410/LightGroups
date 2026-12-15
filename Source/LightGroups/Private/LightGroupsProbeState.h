#pragma once

#include "FGSaveInterface.h"
#include "Subsystem/ModSubsystem.h"
#include "LightGroupsProbeState.generated.h"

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

UCLASS()
class ALightGroupsProbeState : public AModSubsystem, public IFGSaveInterface
{
    GENERATED_BODY()

public:
    ALightGroupsProbeState();
    static ALightGroupsProbeState* Find(UWorld& World);
    bool CanEditSavedState() const;
    bool IsPanelPriority() const { return bPanelPriority; }
    void SetPanelPriority(bool bNewPanelPriority);
    const TMap<FString, FLightGroupsSavedMembership>& GetMemberships() const { return Memberships; }
    void SetMembership(const FString& FixturePath, const FLightGroupsSavedMembership& Membership);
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
    bool bLegacyPresetsPending = false;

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
