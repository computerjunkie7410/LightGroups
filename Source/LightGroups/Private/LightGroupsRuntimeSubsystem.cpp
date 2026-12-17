#include "LightGroupsRuntimeSubsystem.h"
#include "LightGroupsSaveSettings.h"

#include "Buildables/FGBuildableLightsControlPanel.h"
#include "Buildables/FGBuildableLightSource.h"
#include "Engine/World.h"
#include "FGBuildableSubsystem.h"
#include "SessionSettings/SessionSettingsManager.h"
#include "Subsystem/SubsystemActorManager.h"
#include "TimerManager.h"

namespace
{
    FString DescribeLight(const AFGBuildableLightSource& Light)
    {
        const FLightSourceControlData Data = Light.GetLightControlData();
        return FString::Printf(TEXT("slot=%d intensity=%.3f enabled=%d night-only=%d color=%s powered=%d should-be-on=%d"),
            Data.ColorSlotIndex, Data.Intensity, Light.IsLightEnabled(),
            Data.IsTimeOfDayAware, *Light.GetCurrentLightColor().ToString(), Light.HasPower(), Light.ShouldLightBeOn());
    }
}

ALightGroupsRuntimeSubsystem::ALightGroupsRuntimeSubsystem()
{
    ReplicationPolicy = ESubsystemReplicationPolicy::SpawnOnServer;
}

ALightGroupsRuntimeSubsystem* ALightGroupsRuntimeSubsystem::Find(UWorld& World)
{
    USubsystemActorManager* Manager = World.GetSubsystem<USubsystemActorManager>();
    return Manager ? Manager->GetSubsystemActor<ALightGroupsRuntimeSubsystem>() : nullptr;
}

const FLightGroupsSavedGroup* ALightGroupsRuntimeSubsystem::FindControllingGroup(AFGBuildableLightSource& Light)
{
    UWorld* World = Light.GetWorld();
    if (!World || World->bIsTearingDown)
    {
        return nullptr;
    }
    if (ALightGroupsRuntimeSubsystem* Runtime = Find(*World))
    {
        const FMember* Member = Runtime->Members.Find(&Light);
        return Member && Member->bGroupApplied ? Runtime->GetGroups().Find(Member->GroupId) : nullptr;
    }
    const ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*World);
    return State && !State->HasAuthority() ? State->FindControllingGroup(Light) : nullptr;
}

void ALightGroupsRuntimeSubsystem::RefreshFixtureColor(AFGBuildableLightSource& Light)
{
    if (!Light.HasActorBegunPlay() || Light.GetIsDismantled() || Light.GetNetMode() == NM_DedicatedServer)
    {
        return;
    }
    const int32 Slot = Light.GetLightControlData().ColorSlotIndex;
    if (!FLightGroupsPalette::IsValidSlot(Slot))
    {
        return;
    }
    if (const FLightGroupsSavedGroup* Group = FindControllingGroup(Light))
    {
        if (Group->Palette[Slot] != Light.GetCurrentLightColor())
        {
            Light.OnLightColorSlotsUpdated(Group->Palette.ToArray());
        }
    }
    else if (const AFGBuildableSubsystem* Buildables = AFGBuildableSubsystem::Get(Light.GetWorld()))
    {
        const TArray<FLinearColor> Colors = Buildables->GetBuildableLightColorSlots();
        if (Colors.IsValidIndex(Slot) && Colors[Slot] != Light.GetCurrentLightColor())
        {
            Light.OnLightColorSlotsUpdated(Colors);
        }
    }
}

void ALightGroupsRuntimeSubsystem::BeginPlay()
{
    Super::BeginPlay();
    QueueMembershipRestore();
}

void ALightGroupsRuntimeSubsystem::QueueMembershipRestore()
{
    // Allow fixtures and panels to finish BeginPlay before restoring saved memberships.
    GetWorldTimerManager().SetTimerForNextTick(this, &ALightGroupsRuntimeSubsystem::RestoreLoadedMemberships);
}

void ALightGroupsRuntimeSubsystem::TrackPanel(AFGBuildableLightsControlPanel& LightPanel)
{
    KnownPanels.FindOrAdd(&LightPanel);
    LightPanel.mOnControlledBuildablesChanged.AddUniqueDynamic(this, &ALightGroupsRuntimeSubsystem::OnCoverageChanged);
    LightPanel.OnEndPlay.AddUniqueDynamic(this, &ALightGroupsRuntimeSubsystem::OnPanelEnded);
}

void ALightGroupsRuntimeSubsystem::RecordPanelApplication(AFGBuildableLightsControlPanel& LightPanel)
{
    KnownPanels.FindOrAdd(&LightPanel) = ++PanelApplicationSequence;
}

void ALightGroupsRuntimeSubsystem::RestoreLoadedMemberships()
{
    ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*GetWorld());
    if (bReadyToRestoreFixtures || !State || !State->CanEditSavedState())
    {
        return;
    }

    if (USessionSettingsManager* Settings = GetWorld()->GetSubsystem<USessionSettingsManager>();
        Settings && Settings->FindUserSetting(ULightGroupsSaveSettings::PriorityId))
    {
        bPanelPriority = Settings->GetIntOptionValue(ULightGroupsSaveSettings::PriorityId)
            == ULightGroupsSaveSettings::PanelPriority;
        Settings->SubscribeToOptionUpdate(ULightGroupsSaveSettings::PriorityId,
            FOnOptionUpdated::CreateUObject(this, &ALightGroupsRuntimeSubsystem::OnControlPriorityChanged));
        UE_LOG(LogLightGroups, Display, TEXT("Mod Savegame Settings control priority initialized: %s"),
            bPanelPriority ? TEXT("panel") : TEXT("group"));
    }

    bReadyToRestoreFixtures = true;
    TArray<FString> FixturePaths;
    State->GetMemberships().GetKeys(FixturePaths);
    for (const FString& Path : FixturePaths)
    {
        if (AFGBuildableLightSource* Light = FindObject<AFGBuildableLightSource>(nullptr, *Path))
        {
            RestoreFixtureMembership(*Light);
        }
    }
    State->PublishRemoteState();
}

void ALightGroupsRuntimeSubsystem::OnControlPriorityChanged(FString, FVariant Value)
{
    if (Value.GetType() != EVariantTypes::Int32)
    {
        return;
    }
    const int32 Priority = Value.GetValue<int32>();
    if (Priority != ULightGroupsSaveSettings::PanelPriority && Priority != ULightGroupsSaveSettings::GroupPriority)
    {
        return;
    }
    ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*GetWorld());
    const bool bNewPanelPriority = Priority == ULightGroupsSaveSettings::PanelPriority;
    if (State && State->CanEditSavedState() && bPanelPriority != bNewPanelPriority)
    {
        bPanelPriority = bNewPanelPriority;
        RecheckAssignments();
        UE_LOG(LogLightGroups, Display, TEXT("Mod Savegame Settings applied control priority: %s"),
            bNewPanelPriority ? TEXT("panel") : TEXT("group"));
    }
}

void ALightGroupsRuntimeSubsystem::QueueFixtureRestore(AFGBuildableLightSource& Light)
{
    if (!bReadyToRestoreFixtures)
    {
        return; // The initial restore scans all saved fixtures after loading Control Priority.
    }
    ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*GetWorld());
    if (State && State->CanEditSavedState() && State->GetMemberships().Contains(Light.GetPathName()))
    {
        const TWeakObjectPtr<AFGBuildableLightSource> Fixture = &Light;
        GetWorld()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, Fixture]
        {
            if (AFGBuildableLightSource* Available = Fixture.Get())
            {
                RestoreFixtureMembership(*Available);
            }
        }));
    }
}

void ALightGroupsRuntimeSubsystem::RestoreFixtureMembership(AFGBuildableLightSource& Light)
{
    if (Light.GetWorld() != GetWorld() || !Light.HasActorBegunPlay() || Light.GetIsDismantled() || Members.Contains(&Light))
    {
        return;
    }
    ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*GetWorld());
    const FMember* Record = State && State->CanEditSavedState() ? State->GetMemberships().Find(Light.GetPathName()) : nullptr;
    if (Record)
    {
        FMember& Member = Members.Add(&Light, *Record);
        Reconcile(Light, Member);
        if (Member.GroupId == 0)
        {
            Members.Remove(&Light);
        }
        UE_LOG(LogLightGroups, Display, TEXT("Restored fixture membership: %s; %s"), *Light.GetPathName(), *DescribeAssignment(Light));
    }
}

void ALightGroupsRuntimeSubsystem::ForgetLight(AFGBuildableLightSource& Light, EEndPlayReason::Type Reason)
{
    Members.Remove(&Light);
    if (ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*GetWorld()))
    {
        if (Reason == EEndPlayReason::Destroyed && Light.GetIsDismantled())
        {
            State->SetMembership(Light, {});
        }
        else
        {
            State->ForgetFixture(Light);
        }
    }
}

void ALightGroupsRuntimeSubsystem::OnPanelEnded(AActor* Actor, EEndPlayReason::Type Reason)
{
    KnownPanels.Remove(Cast<AFGBuildableLightsControlPanel>(Actor));
    if (Reason == EEndPlayReason::Destroyed)
    {
        RecheckAssignments();
    }
}

bool ALightGroupsRuntimeSubsystem::BlocksNativeEdit(AFGBuildableLightSource& Light) const
{
    const FMember* Member = Members.Find(&Light);
    return ApplyingLight.Get() != &Light && Member && Member->bGroupApplied;
}

int32 ALightGroupsRuntimeSubsystem::GetAssignedGroup(AFGBuildableLightSource& Light) const
{
    const FMember* Member = Members.Find(&Light);
    return Member ? Member->GroupId : 0;
}

const TMap<int32, FLightGroupsSavedGroup>& ALightGroupsRuntimeSubsystem::GetGroups() const
{
    if (ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*GetWorld()))
    {
        return State->GetGroups();
    }
    return ALightGroupsProbeState::DefaultGroups();
}

bool ALightGroupsRuntimeSubsystem::AssignGroup(AFGBuildableLightSource& Light, int32 GroupId)
{
    const ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*GetWorld());
    if (!HasAuthority() || !State || !State->CanEditSavedState()
        || Light.GetWorld() != GetWorld() || Light.GetIsDismantled()
        || (GroupId != 0 && !GetGroups().Contains(GroupId)))
    {
        return false;
    }
    RestoreFixtureMembership(Light);

    if (GetAssignedGroup(Light) == GroupId)
    {
        return true;
    }
    const FString Before = FString::Printf(TEXT("%s; %s"), *DescribeAssignment(Light), *DescribeLight(Light));
    FMember& Member = Members.FindOrAdd(&Light);
    Member.GroupId = GroupId;
    Reconcile(Light, Member);
    if (GroupId == 0)
    {
        Members.Remove(&Light);
    }
    UE_LOG(LogLightGroups, Display, TEXT("Fixture group changed: %s | before [%s] | after [%s; %s]"),
        *Light.GetPathName(), *Before, *DescribeAssignment(Light), *DescribeLight(Light));
    LightGroups::OnLightChanged.Broadcast(Light);
    return true;
}

void ALightGroupsRuntimeSubsystem::AssignCopiedGroup(AFGBuildableLightSource& Light, int32 GroupId)
{
    AssignGroup(Light, GetGroups().Contains(GroupId) ? GroupId : 0);
}

bool ALightGroupsRuntimeSubsystem::SaveGroup(int32& GroupId, FLightGroupsSavedGroup Group, FText& Error)
{
    ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*GetWorld());
    if (!State)
    {
        return false;
    }

    const FLightGroupsSavedGroup* Previous = State->GetGroups().Find(GroupId);
    const TOptional<FLightGroupsSavedGroup> Before = Previous ? TOptional<FLightGroupsSavedGroup>(*Previous)
        : TOptional<FLightGroupsSavedGroup>();
    if (!State->SaveGroup(GroupId, MoveTemp(Group), Error))
    {
        return false;
    }
    if (Before.IsSet())
    {
        const FLightGroupsSavedGroup& Saved = State->GetGroups().FindChecked(GroupId);
        const bool bFixtureSettingsChanged = Saved.Intensity != Before->Intensity || Saved.bEnabled != Before->bEnabled
            || Saved.bNightOnly != Before->bNightOnly || !Saved.HasSameSelectedColor(*Before);
        if (bFixtureSettingsChanged)
        {
            for (auto& [Fixture, Membership] : Members)
            {
                if (AFGBuildableLightSource* Light = Fixture.Get(); Light && Membership.GroupId == GroupId
                    && Membership.bGroupApplied && !Light->GetIsDismantled())
                {
                    Reconcile(*Light, Membership);
                }
            }
        }
    }
    ALightGroupsProbeState::OnRemoteStateChanged.Broadcast(*GetWorld());
    return true;
}

bool ALightGroupsRuntimeSubsystem::DeleteGroup(int32 GroupId)
{
    ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*GetWorld());
    if (!State || !State->CanEditSavedState() || !GetGroups().Contains(GroupId))
    {
        return false;
    }
    TArray<TWeakObjectPtr<AFGBuildableLightSource>> Affected;
    for (const auto& Entry : Members)
    {
        if (Entry.Value.GroupId == GroupId)
        {
            Affected.Add(Entry.Key);
        }
    }
    for (const auto& Fixture : Affected)
    {
        if (AFGBuildableLightSource* Light = Fixture.Get())
        {
            AssignGroup(*Light, 0);
        }
    }
    return State->DeleteGroup(GroupId);
}

FText ALightGroupsRuntimeSubsystem::GetControllingGroupName(AFGBuildableLightSource& Light) const
{
    const FMember* Member = Members.Find(&Light);
    if (!Member || !Member->bGroupApplied)
    {
        return FText::GetEmpty();
    }
    const FLightGroupsSavedGroup* Group = GetGroups().Find(Member->GroupId);
    return Group ? FText::FromString(Group->Name) : FText::GetEmpty();
}

FString ALightGroupsRuntimeSubsystem::DescribeAssignment(AFGBuildableLightSource& Light) const
{
    const FMember* Member = Members.Find(&Light);
    const TCHAR* Priority = bPanelPriority ? TEXT("Panel priority") : TEXT("Group priority");
    const FLightGroupsSavedGroup* Group = Member ? GetGroups().Find(Member->GroupId) : nullptr;
    if (!Group)
    {
        return FString::Printf(TEXT("Unassigned   |   %s"), Priority);
    }
    return FString::Printf(TEXT("Group: %s   |   Source: %s   |   %s"),
        *Group->Name,
        Member->bGroupApplied ? TEXT("Light Group") : TEXT("Vanilla controls"), Priority);
}

void ALightGroupsRuntimeSubsystem::ApplyPanel(AFGBuildableLightSource& Light, AFGBuildableLightsControlPanel& LightPanel)
{
    Light.SetLightControlData(LightPanel.GetLightControlData());
    Light.SetLightEnabled(LightPanel.IsLightEnabled());
}

void ALightGroupsRuntimeSubsystem::Reconcile(AFGBuildableLightSource& Light, FMember& Member)
{
    AFGBuildableLightsControlPanel* CoveringPanel = nullptr;
    uint64 LatestApplication = 0;
    for (const auto& [Panel, Application] : KnownPanels)
    {
        AFGBuildableLightsControlPanel* Candidate = Panel.Get();
        if (Candidate && !Candidate->GetIsDismantled()
            && Candidate->GetControlledBuildables(AFGBuildableLightSource::StaticClass()).Contains(&Light))
        {
            // Panel applications overwrite fixture settings in call order. Use a stable fallback before any write.
            if (!CoveringPanel || Application > LatestApplication
                || (Application == LatestApplication && Candidate->GetPathName() < CoveringPanel->GetPathName()))
            {
                CoveringPanel = Candidate;
                LatestApplication = Application;
            }
        }
    }

    const bool bHadGroup = Member.bGroupApplied;
    const FLightGroupsSavedGroup* Group = GetGroups().Find(Member.GroupId);
    Member.bGroupApplied = Group && (!bPanelPriority || !CoveringPanel);
    TGuardValue<TWeakObjectPtr<AFGBuildableLightSource>> Applying(ApplyingLight, &Light);
    if (Member.bGroupApplied)
    {
        FLightSourceControlData Desired;
        Desired.Intensity = Group->Intensity;
        Desired.IsTimeOfDayAware = Group->bNightOnly;
        Desired.ColorSlotIndex = FMath::Max(0, Group->Preset);
        const FLightSourceControlData Actual = Light.GetLightControlData();
        if (Actual.ColorSlotIndex != Desired.ColorSlotIndex || Actual.IsTimeOfDayAware != Desired.IsTimeOfDayAware
            || !FMath::IsNearlyEqual(Actual.Intensity, Desired.Intensity))
        {
            Light.SetLightControlData(Desired);
        }
        if (Light.IsLightEnabled() != Group->bEnabled)
        {
            Light.SetLightEnabled(Group->bEnabled);
        }
    }
    else if (bHadGroup)
    {
        if (CoveringPanel)
        {
            ApplyPanel(Light, *CoveringPanel);
        }
        else
        {
            const AFGBuildableLightSource* Defaults = Light.GetClass()->GetDefaultObject<AFGBuildableLightSource>();
            Light.SetLightControlData(Defaults->GetLightControlData());
            Light.SetLightEnabled(Defaults->IsLightEnabled());
        }
    }
    if (ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*GetWorld()))
    {
        State->SetMembership(Light, Member);
    }
    if (bHadGroup || Member.bGroupApplied)
    {
        RefreshFixtureColor(Light);
    }
    if (bHadGroup != Member.bGroupApplied)
    {
        LightGroups::OnLightChanged.Broadcast(Light);
    }
}

void ALightGroupsRuntimeSubsystem::RecheckAssignments()
{
    if (ApplyingLight.IsValid())
    {
        return;
    }
    for (auto It = Members.CreateIterator(); It; ++It)
    {
        AFGBuildableLightSource* Light = It.Key().Get();
        if (Light && !Light->GetIsDismantled())
        {
            Reconcile(*Light, It.Value());
        }
        else
        {
            It.RemoveCurrent();
        }
    }
}

void ALightGroupsRuntimeSubsystem::OnCoverageChanged()
{
    RecheckAssignments();
}
