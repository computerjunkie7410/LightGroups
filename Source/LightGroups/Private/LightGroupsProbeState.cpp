#include "LightGroupsProbeState.h"

#include "Engine/World.h"
#include "FGBuildableSubsystem.h"
#include "LightGroupsProbeCommand.h"
#include "Subsystem/SubsystemActorManager.h"

#define LOCTEXT_NAMESPACE "LightGroupsState"

const TMap<int32, FLightGroupsSavedGroup>& ALightGroupsProbeState::DefaultGroups()
{
    static const TMap<int32, FLightGroupsSavedGroup> Defaults{
        {1, {TEXT("Group A"), FLinearColor::White, 1, 0.30f}},
        {2, {TEXT("Group B"), FLinearColor::White, 4, 0.45f}}
    };
    return Defaults;
}

ALightGroupsProbeState::ALightGroupsProbeState() : Groups(DefaultGroups())
{
}

ALightGroupsProbeState* ALightGroupsProbeState::Find(UWorld& World)
{
    USubsystemActorManager* Manager = World.GetSubsystem<USubsystemActorManager>();
    return Manager ? Manager->GetSubsystemActor<ALightGroupsProbeState>() : nullptr;
}

bool ALightGroupsProbeState::CanEditSavedState() const
{
    return HasAuthority() && GetNetMode() == NM_Standalone && SchemaVersion == CurrentSchemaVersion;
}

const TMap<int32, FLightGroupsSavedGroup>& ALightGroupsProbeState::GetGroups()
{
    MigrateLegacyPresets();
    return Groups;
}

void ALightGroupsProbeState::MigrateLegacyPresets()
{
    if (!bLegacyPresetsPending || !CanEditSavedState())
    {
        return;
    }
    AFGBuildableSubsystem* Buildables = AFGBuildableSubsystem::Get(GetWorld());
    const TArray<FLinearColor> Palette = Buildables ? Buildables->GetBuildableLightColorSlots() : TArray<FLinearColor>();
    if (Palette.IsEmpty())
    {
        return;
    }
    for (auto& [Id, Group] : Groups)
    {
        if (Group.Preset != INDEX_NONE)
        {
            continue;
        }
        Group.Preset = 0;
        float Nearest = TNumericLimits<float>::Max();
        for (int32 Slot = 0; Slot < FMath::Min(Palette.Num(), 7); ++Slot)
        {
            const FLinearColor& Color = Palette[Slot];
            const float Distance = FMath::Square(Color.R - Group.Color.R)
                + FMath::Square(Color.G - Group.Color.G) + FMath::Square(Color.B - Group.Color.B);
            if (Distance < Nearest)
            {
                Nearest = Distance;
                Group.Preset = Slot;
            }
        }
        UE_LOG(LogLightGroupsProbe, Display, TEXT("Migrated group %d from legacy color %s to live preset slot %d"),
            Id, *Group.Color.ToString(), Group.Preset);
        Group.Color = FLinearColor::White;
    }
    bLegacyPresetsPending = false;
}

void ALightGroupsProbeState::SetPanelPriority(bool bNewPanelPriority)
{
    if (CanEditSavedState())
    {
        bPanelPriority = bNewPanelPriority;
    }
}

void ALightGroupsProbeState::SetMembership(const FString& FixturePath, const FLightGroupsSavedMembership& Membership)
{
    if (!CanEditSavedState())
    {
        return;
    }
    if (Membership.GroupId == 0 && !Membership.bGroupApplied)
    {
        Memberships.Remove(FixturePath);
    }
    else
    {
        Memberships.Add(FixturePath, Membership);
    }
}

bool ALightGroupsProbeState::SaveGroup(int32& GroupId, FLightGroupsSavedGroup Group, FText& Error)
{
    const FLightGroupsSavedGroup* Existing = Groups.Find(GroupId);
    if (!CanEditSavedState() || (GroupId != 0 && !Existing))
    {
        Error = LOCTEXT("MissingGroup", "This group is no longer available.");
        return false;
    }
    Group.Name.TrimStartAndEndInline();
    const bool bNameChanged = !Existing || !Group.Name.Equals(Existing->Name, ESearchCase::CaseSensitive);
    if (Group.Name.IsEmpty() || (bNameChanged && Group.Name.Len() > FLightGroupsSavedGroup::MaxNameLength)
        || Group.Name.Contains(TEXT("\n")) || Group.Name.Contains(TEXT("\r")))
    {
        Error = FText::Format(LOCTEXT("InvalidNameLength", "Enter a group name of 1–{0} characters."),
            FLightGroupsSavedGroup::MaxNameLength);
        return false;
    }
    for (const auto& Entry : Groups)
    {
        if (Entry.Key != GroupId && Entry.Value.Name.Equals(Group.Name, ESearchCase::IgnoreCase))
        {
            Error = LOCTEXT("DuplicateName", "That group name is already in use.");
            return false;
        }
    }
    if (!FMath::IsFinite(Group.Intensity) || Group.Intensity < FLightGroupsSavedGroup::MinIntensity
        || Group.Intensity > FLightGroupsSavedGroup::MaxIntensity
        || Group.Preset < 0 || Group.Preset > 6)
    {
        Error = LOCTEXT("InvalidSettings", "Enter valid color and brightness settings.");
        return false;
    }
    if (GroupId == 0)
    {
        GroupId = NextGroupId++;
    }
    Groups.Add(GroupId, MoveTemp(Group));
    UE_LOG(LogLightGroupsProbe, Display, TEXT("Saved light group %d: %s"), GroupId, *Groups.FindChecked(GroupId).Name);
    return true;
}

bool ALightGroupsProbeState::DeleteGroup(int32 GroupId)
{
    if (!CanEditSavedState() || Groups.Remove(GroupId) == 0)
    {
        return false;
    }
    for (auto It = Memberships.CreateIterator(); It; ++It)
    {
        if (It.Value().GroupId == GroupId)
        {
            if (It.Value().bGroupApplied)
            {
                // A streamed-out fixture still needs its native settings restored when it returns.
                It.Value().GroupId = 0;
            }
            else
            {
                It.RemoveCurrent();
            }
        }
    }
    UE_LOG(LogLightGroupsProbe, Display, TEXT("Deleted light group %d"), GroupId);
    return true;
}

bool ALightGroupsProbeState::ShouldSave_Implementation() const
{
    return HasAuthority();
}

void ALightGroupsProbeState::PreSaveGame_Implementation(int32, int32)
{
    MigrateLegacyPresets();
    UE_LOG(LogLightGroupsProbe, Display, TEXT("Saving fixture memberships: schema=%d count=%d priority=%s"),
        SchemaVersion, Memberships.Num(), bPanelPriority ? TEXT("panel") : TEXT("group"));
}

void ALightGroupsProbeState::PostLoadGame_Implementation(int32, int32)
{
    if (SchemaVersion == 1 || SchemaVersion == CurrentSchemaVersion)
    {
        for (auto& Entry : Memberships)
        {
            if (Entry.Value.GroupId == 0 && Entry.Value.Group != ELightGroupsProbeGroup::None)
            {
                Entry.Value.GroupId = static_cast<int32>(Entry.Value.Group);
            }
            Entry.Value.Group = ELightGroupsProbeGroup::None;
        }
        for (auto& Entry : Groups)
        {
            float& Intensity = Entry.Value.Intensity;
            if (FMath::IsFinite(Intensity) && Intensity < FLightGroupsSavedGroup::MinIntensity)
            {
                UE_LOG(LogLightGroupsProbe, Display, TEXT("Raised old group %d intensity from %.3f to the native minimum"),
                    Entry.Key, Intensity);
                Intensity = FLightGroupsSavedGroup::MinIntensity;
            }
        }
        SchemaVersion = CurrentSchemaVersion;
        bLegacyPresetsPending = true;
    }
    UE_LOG(LogLightGroupsProbe, Display, TEXT("Loaded fixture memberships: schema=%d count=%d priority=%s"),
        SchemaVersion, Memberships.Num(), bPanelPriority ? TEXT("panel") : TEXT("group"));
    if (SchemaVersion != CurrentSchemaVersion)
    {
        UE_LOG(LogLightGroupsProbe, Warning, TEXT("Unsupported Light Groups save schema %d; saved state editing is disabled"), SchemaVersion);
    }
}

#undef LOCTEXT_NAMESPACE
