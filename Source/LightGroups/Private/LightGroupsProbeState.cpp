#include "LightGroupsProbeState.h"

#include "Buildables/FGBuildableLightSource.h"
#include "Engine/World.h"
#include "FGBuildableSubsystem.h"
#include "LightGroupsProbeCommand.h"
#include "Net/UnrealNetwork.h"
#include "Subsystem/SubsystemActorManager.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "LightGroupsState"

TMulticastDelegate<void(UWorld&)> ALightGroupsProbeState::OnRemoteStateChanged;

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
    ReplicationPolicy = ESubsystemReplicationPolicy::SpawnOnServer_Replicate;
    bAlwaysRelevant = true;
}

ALightGroupsProbeState* ALightGroupsProbeState::Find(UWorld& World)
{
    USubsystemActorManager* Manager = World.GetSubsystem<USubsystemActorManager>();
    return Manager ? Manager->GetSubsystemActor<ALightGroupsProbeState>() : nullptr;
}

bool ALightGroupsProbeState::CanEditSavedState() const
{
    return HasAuthority() && SchemaVersion == CurrentSchemaVersion;
}

void ALightGroupsProbeState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ALightGroupsProbeState, RemoteState);
}

void ALightGroupsProbeState::QueueRemoteStateUpdate()
{
    if (GetNetMode() != NM_Standalone && !bRemoteUpdateQueued && !GetWorld()->bIsTearingDown)
    {
        bRemoteUpdateQueued = true;
        GetWorldTimerManager().SetTimerForNextTick(this, &ALightGroupsProbeState::PublishRemoteState);
    }
}

void ALightGroupsProbeState::PublishRemoteState()
{
    bRemoteUpdateQueued = false;
    if (GetNetMode() == NM_Standalone || !CanEditSavedState() || GetWorld()->bIsTearingDown)
    {
        return;
    }
    MigrateLegacyPresets();
    TMap<int32, int32> MemberCounts;
    RemoteState.Memberships.Reset(LoadedMembers.Num());
    for (const auto& [Path, Membership] : Memberships)
    {
        if (Membership.GroupId != 0)
        {
            ++MemberCounts.FindOrAdd(Membership.GroupId);
            if (AFGBuildableLightSource* Fixture = LoadedMembers.FindRef(Path).Get())
            {
                RemoteState.Memberships.Add({Fixture, Membership.GroupId, Membership.bGroupApplied});
            }
        }
    }
    RemoteState.Groups.Reset(Groups.Num());
    for (const auto& [Id, Group] : Groups)
    {
        RemoteState.Groups.Add({Id, Group, MemberCounts.FindRef(Id)});
    }
    RemoteState.bReady = true;
    ForceNetUpdate();
}

void ALightGroupsProbeState::OnRep_RemoteState()
{
    Groups.Reset();
    for (const FLightGroupsReplicatedGroup& Group : RemoteState.Groups)
    {
        Groups.Add(Group.Id, Group.Settings);
    }
    OnRemoteStateChanged.Broadcast(*GetWorld());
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

FLightGroupsSavedMembership ALightGroupsProbeState::GetFixtureMembership(const AFGBuildableLightSource& Fixture) const
{
    if (HasAuthority())
    {
        return Memberships.FindRef(Fixture.GetPathName());
    }
    const FLightGroupsReplicatedMembership* Member = RemoteState.Memberships.FindByPredicate(
        [&Fixture](const FLightGroupsReplicatedMembership& Entry) { return Entry.Fixture == &Fixture; });
    return Member ? FLightGroupsSavedMembership{ELightGroupsProbeGroup::None, Member->GroupId, Member->bGroupApplied}
        : FLightGroupsSavedMembership{};
}

void ALightGroupsProbeState::SetMembership(AFGBuildableLightSource& Fixture, const FLightGroupsSavedMembership& Membership)
{
    if (!CanEditSavedState())
    {
        return;
    }
    const FString FixturePath = Fixture.GetPathName();
    if (Membership.GroupId == 0 && !Membership.bGroupApplied)
    {
        ForgetFixture(Fixture);
        if (Memberships.Remove(FixturePath) != 0)
        {
            QueueRemoteStateUpdate();
        }
    }
    else
    {
        if (Membership.GroupId != 0 && LoadedMembers.FindRef(FixturePath).Get() != &Fixture)
        {
            LoadedMembers.Add(FixturePath, &Fixture);
            QueueRemoteStateUpdate();
        }
        const FLightGroupsSavedMembership* Previous = Memberships.Find(FixturePath);
        if (!Previous || Previous->GroupId != Membership.GroupId || Previous->bGroupApplied != Membership.bGroupApplied)
        {
            Memberships.Add(FixturePath, Membership);
            QueueRemoteStateUpdate();
        }
    }
}

void ALightGroupsProbeState::ForgetFixture(const AFGBuildableLightSource& Fixture)
{
    if (LoadedMembers.Remove(Fixture.GetPathName()) != 0)
    {
        QueueRemoteStateUpdate();
    }
}

int32 ALightGroupsProbeState::CountAssignedLights(int32 GroupId) const
{
    if (!HasAuthority())
    {
        const FLightGroupsReplicatedGroup* Group = RemoteState.Groups.FindByPredicate(
            [GroupId](const FLightGroupsReplicatedGroup& Entry) { return Entry.Id == GroupId; });
        return Group ? Group->MemberCount : 0;
    }
    int32 Count = 0;
    for (const auto& [Path, Membership] : Memberships)
    {
        Count += Membership.GroupId == GroupId;
    }
    return Count;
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
    Group.Revision = Existing ? Existing->Revision + 1 : 1;
    Group.Color = FLinearColor::White;
    if (GroupId == 0)
    {
        GroupId = NextGroupId++;
    }
    Groups.Add(GroupId, MoveTemp(Group));
    QueueRemoteStateUpdate();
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
            LoadedMembers.Remove(It.Key());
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
    QueueRemoteStateUpdate();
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
