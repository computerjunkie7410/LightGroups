#include "LightGroupsProbeState.h"

#include "Buildables/FGBuildableLightSource.h"
#include "Engine/World.h"
#include "FGBuildableLightSettings.h"
#include "FGBuildableSubsystem.h"
#include "FGGameState.h"
#include "LightGroupsRuntimeSubsystem.h"
#include "Net/UnrealNetwork.h"
#include "Subsystem/SubsystemActorManager.h"
#include "TimerManager.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "LightGroupsState"

TMulticastDelegate<void(UWorld&)> ALightGroupsProbeState::OnRemoteStateChanged;

namespace
{
    TMap<TWeakObjectPtr<UWorld>, TWeakObjectPtr<AFGGameState>> LoadedWorldPalettes;

    bool IsFiniteRGB(const FLinearColor& Color)
    {
        return FMath::IsFinite(Color.R) && FMath::IsFinite(Color.G) && FMath::IsFinite(Color.B);
    }

    bool IsFiniteColor(const FLinearColor& Color)
    {
        return IsFiniteRGB(Color) && FMath::IsFinite(Color.A);
    }
}

const FLinearColor& FLightGroupsPalette::operator[](int32 Slot) const
{
    const FLinearColor* const Slots[] = {&Slot0, &Slot1, &Slot2, &Slot3, &Slot4, &Slot5, &Slot6};
    check(IsValidSlot(Slot));
    return *Slots[Slot];
}

FLinearColor& FLightGroupsPalette::operator[](int32 Slot)
{
    return const_cast<FLinearColor&>(AsConst(*this)[Slot]);
}

TArray<FLinearColor> FLightGroupsPalette::ToArray() const
{
    return {Slot0, Slot1, Slot2, Slot3, Slot4, Slot5, Slot6};
}

FLightGroupsPalette FLightGroupsPalette::FactoryDefaults()
{
    const TArray<FLinearColor>& Colors = UFGBuildableLightSettings::Get()->mDefaultColorSlots;
    FLightGroupsPalette Palette;
    if (ensure(Colors.Num() == NumSlots))
    {
        for (int32 Slot = 0; Slot < NumSlots; ++Slot)
        {
            Palette[Slot] = Colors[Slot];
        }
    }
    return Palette;
}

const TMap<int32, FLightGroupsSavedGroup>& ALightGroupsProbeState::DefaultGroups()
{
    static const TMap<int32, FLightGroupsSavedGroup> Defaults{
        {1, {TEXT("Group A"), FLinearColor::White, 1, 0.30f, true, false, FLightGroupsPalette::FactoryDefaults()}},
        {2, {TEXT("Group B"), FLinearColor::White, 4, 0.45f, true, false, FLightGroupsPalette::FactoryDefaults()}}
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
    auto PreviousMembers = MoveTemp(RemoteMembers);
    RemoteMembers.Reset();
    const auto PreviousGroups = MoveTemp(Groups);
    Groups.Reset();
    for (const FLightGroupsReplicatedGroup& Group : RemoteState.Groups)
    {
        Groups.Add(Group.Id, Group.Settings);
    }
    for (const FLightGroupsReplicatedMembership& Member : RemoteState.Memberships)
    {
        if (Member.Fixture)
        {
            RemoteMembers.Add(Member.Fixture.Get(), {ELightGroupsProbeGroup::None, Member.GroupId, Member.bGroupApplied});
        }
    }
    for (const auto& [Fixture, Member] : RemoteMembers)
    {
        const FLightGroupsSavedMembership Previous = PreviousMembers.FindRef(Fixture);
        const FLightGroupsSavedGroup* Before = Previous.bGroupApplied ? PreviousGroups.Find(Previous.GroupId) : nullptr;
        const FLightGroupsSavedGroup* After = Member.bGroupApplied ? Groups.Find(Member.GroupId) : nullptr;
        const bool bColorChanged = Before && After ? !After->HasSameSelectedColor(*Before) : Before != After;
        if (AFGBuildableLightSource* Light = Fixture.Get(); Light && bColorChanged)
        {
            ALightGroupsRuntimeSubsystem::RefreshFixtureColor(*Light);
        }
        PreviousMembers.Remove(Fixture);
    }
    for (const auto& [Fixture, Member] : PreviousMembers)
    {
        if (AFGBuildableLightSource* Light = Fixture.Get(); Light && Member.bGroupApplied)
        {
            ALightGroupsRuntimeSubsystem::RefreshFixtureColor(*Light);
        }
    }
    OnRemoteStateChanged.Broadcast(*GetWorld());
}

void ALightGroupsProbeState::MarkWorldPaletteLoaded(AFGGameState& GameState)
{
    UWorld* World = GameState.GetWorld();
    if (!World || !GameState.HasAuthority() || World->GetGameState() != &GameState)
    {
        return;
    }
    for (auto It = LoadedWorldPalettes.CreateIterator(); It; ++It)
    {
        if (!It.Key().IsValid() || !It.Value().IsValid())
        {
            It.RemoveCurrent();
        }
    }
    LoadedWorldPalettes.Add(World, &GameState);
    if (ALightGroupsProbeState* State = Find(*World); State && State->HasActorBegunPlay())
    {
        State->TryMigratePalette();
    }
}

void ALightGroupsProbeState::BeginPlay()
{
    Super::BeginPlay();
    if (!HasAuthority())
    {
        return;
    }
    if (!bLoadedSavedState)
    {
        SchemaVersion = CurrentSchemaVersion;
    }
    else if (SchemaVersion == 1 || SchemaVersion == 2)
    {
        if (AFGBuildableSubsystem* Buildables = AFGBuildableSubsystem::Get(GetWorld()))
        {
            Buildables->mOnBuildableLightColorSlotsUpdated.AddUniqueDynamic(this, &ALightGroupsProbeState::TryMigratePalette);
        }
        TryMigratePalette();
    }
}

void ALightGroupsProbeState::EndPlay(const EEndPlayReason::Type Reason)
{
    if (AFGBuildableSubsystem* Buildables = AFGBuildableSubsystem::Get(GetWorld()))
    {
        Buildables->mOnBuildableLightColorSlotsUpdated.RemoveDynamic(this, &ALightGroupsProbeState::TryMigratePalette);
    }
    Super::EndPlay(Reason);
}

void ALightGroupsProbeState::TryMigratePalette()
{
    UWorld* World = GetWorld();
    if (!World || World->bIsTearingDown || !HasAuthority() || bMigrationBlocked
        || (SchemaVersion != 1 && SchemaVersion != 2))
    {
        return;
    }
    AFGBuildableSubsystem* Buildables = AFGBuildableSubsystem::Get(World);
    TArray<FLinearColor> Colors;
    if (!Groups.IsEmpty())
    {
        AFGGameState* GameState = World->GetGameState<AFGGameState>();
        if (!Buildables || !GameState || LoadedWorldPalettes.FindRef(World).Get() != GameState)
        {
            return;
        }
        const FArrayProperty* Property = FindFProperty<FArrayProperty>(AFGGameState::StaticClass(),
            TEXT("mBuildableLightColorSlots"));
        const FStructProperty* Entry = Property ? CastField<FStructProperty>(Property->Inner) : nullptr;
        const TArray<FLinearColor>* Saved = Entry && Entry->Struct == TBaseStructure<FLinearColor>::Get()
            ? Property->ContainerPtrToValuePtr<TArray<FLinearColor>>(GameState) : nullptr;
        Colors = Buildables->GetBuildableLightColorSlots();
        if (!Saved || Colors.Num() != FLightGroupsPalette::NumSlots
            || Colors.ContainsByPredicate([](const FLinearColor& Color) { return !IsFiniteColor(Color); })
            || Colors != *Saved)
        {
            UE_LOG(LogLightGroups, Warning, TEXT("Light Groups migration is waiting for seven valid saved world colors"));
            return;
        }
    }

    auto ConvertedGroups = Groups;
    for (auto& [Id, Group] : ConvertedGroups)
    {
        if (Group.Preset == INDEX_NONE && IsFiniteRGB(Group.Color))
        {
            double Nearest = TNumericLimits<double>::Max();
            for (int32 Slot = 0; Slot < Colors.Num(); ++Slot)
            {
                const FLinearColor& Color = Colors[Slot];
                const double Distance = FMath::Square(double(Color.R) - Group.Color.R)
                    + FMath::Square(double(Color.G) - Group.Color.G) + FMath::Square(double(Color.B) - Group.Color.B);
                if (Distance < Nearest)
                {
                    Nearest = Distance;
                    Group.Preset = Slot;
                }
            }
        }
        if (!FLightGroupsPalette::IsValidSlot(Group.Preset))
        {
            bMigrationBlocked = true;
            UE_LOG(LogLightGroups, Warning, TEXT("Light Groups migration stopped: group %d has no valid color selection"), Id);
            return;
        }
        for (int32 Slot = 0; Slot < Colors.Num(); ++Slot)
        {
            Group.Palette[Slot] = Colors[Slot];
        }
        if (FMath::IsFinite(Group.Intensity))
        {
            Group.Intensity = FMath::Max(Group.Intensity, FLightGroupsSavedGroup::MinIntensity);
        }
    }

    for (auto& [Path, Member] : Memberships)
    {
        if (Member.GroupId == 0 && Member.Group != ELightGroupsProbeGroup::None)
        {
            Member.GroupId = static_cast<int32>(Member.Group);
        }
        Member.Group = ELightGroupsProbeGroup::None;
    }
    Groups = MoveTemp(ConvertedGroups);
    SchemaVersion = CurrentSchemaVersion;
    if (Buildables)
    {
        Buildables->mOnBuildableLightColorSlotsUpdated.RemoveDynamic(this, &ALightGroupsProbeState::TryMigratePalette);
    }
    if (ALightGroupsRuntimeSubsystem* Runtime = ALightGroupsRuntimeSubsystem::Find(*World))
    {
        Runtime->QueueMembershipRestore();
    }
    OnRemoteStateChanged.Broadcast(*World);
    UE_LOG(LogLightGroups, Display, TEXT("Migrated %d light groups to save schema %d"), Groups.Num(), SchemaVersion);
}

const FLightGroupsSavedGroup* ALightGroupsProbeState::FindControllingGroup(const AFGBuildableLightSource& Fixture) const
{
    if (HasAuthority() ? !CanEditSavedState() : !HasRemoteState())
    {
        return nullptr;
    }
    const FLightGroupsSavedMembership Member = GetFixtureMembership(Fixture);
    return Member.bGroupApplied ? Groups.Find(Member.GroupId) : nullptr;
}

FLightGroupsSavedMembership ALightGroupsProbeState::GetFixtureMembership(const AFGBuildableLightSource& Fixture) const
{
    if (HasAuthority())
    {
        return Memberships.FindRef(Fixture.GetPathName());
    }
    return RemoteMembers.FindRef(const_cast<AFGBuildableLightSource*>(&Fixture));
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
    if (Existing && Group.Revision != Existing->Revision)
    {
        Error = LOCTEXT("StaleGroup", "This group changed. Select it again to load the latest settings before editing.");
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
        || !FLightGroupsPalette::IsValidSlot(Group.Preset))
    {
        Error = LOCTEXT("InvalidSettings", "Enter valid color and brightness settings.");
        return false;
    }
    const FLightGroupsPalette Baseline = Existing ? Existing->Palette : FLightGroupsPalette::FactoryDefaults();
    for (int32 Slot = 0; Slot < FLightGroupsPalette::NumSlots; ++Slot)
    {
        FLinearColor& Color = Group.Palette[Slot];
        const bool bChanged = Color != Baseline[Slot];
        if (!IsFiniteColor(Color) || (bChanged
            && (FMath::Min3(Color.R, Color.G, Color.B) < 0.f || FMath::Max3(Color.R, Color.G, Color.B) > 1.f)))
        {
            Error = LOCTEXT("InvalidPalette", "Enter valid preset colors.");
            return false;
        }
        if (bChanged)
        {
            Color.A = 1.f;
        }
    }
    Group.Revision = Existing ? Existing->Revision + 1 : 1;
    Group.Color = FLinearColor::White;
    if (GroupId == 0)
    {
        GroupId = NextGroupId++;
    }
    Groups.Add(GroupId, MoveTemp(Group));
    QueueRemoteStateUpdate();
    const FLightGroupsSavedGroup& Saved = Groups.FindChecked(GroupId);
    UE_LOG(LogLightGroups, Display, TEXT("Saved light group %d: %s (night-only=%d enabled=%d)"),
        GroupId, *Saved.Name, Saved.bNightOnly, Saved.bEnabled);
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
    UE_LOG(LogLightGroups, Display, TEXT("Deleted light group %d"), GroupId);
    return true;
}

bool ALightGroupsProbeState::ShouldSave_Implementation() const
{
    return HasAuthority();
}

void ALightGroupsProbeState::PreSaveGame_Implementation(int32, int32)
{
    UE_LOG(LogLightGroups, Display, TEXT("Saving fixture memberships: schema=%d count=%d"),
        SchemaVersion, Memberships.Num());
}

void ALightGroupsProbeState::PostLoadGame_Implementation(int32, int32)
{
    bLoadedSavedState = true;
    UE_LOG(LogLightGroups, Display, TEXT("Loaded fixture memberships: schema=%d count=%d"),
        SchemaVersion, Memberships.Num());
    if (SchemaVersion != 1 && SchemaVersion != 2 && SchemaVersion != CurrentSchemaVersion)
    {
        UE_LOG(LogLightGroups, Warning, TEXT("Unsupported Light Groups save schema %d; saved state editing is disabled"), SchemaVersion);
    }
}

#undef LOCTEXT_NAMESPACE
