#include "LightGroupsProbeCommand.h"
#include "LightGroupsSaveSettings.h"

#include "Buildables/FGBuildableLightsControlPanel.h"
#include "CollisionQueryParams.h"
#include "Command/ChatCommandLibrary.h"
#include "Command/CommandSender.h"
#include "Engine/World.h"
#include "FGCharacterPlayer.h"
#include "FGPlayerController.h"
#include "SessionSettings/SessionSettingsManager.h"
#include "Subsystem/SubsystemActorManager.h"
#include "TimerManager.h"

namespace
{
    constexpr float ProbeRange = 1000.0f;
    // FactoryGame's Interact channel can report fixtures as overlaps.
    constexpr ECollisionChannel InteractChannel = ECC_GameTraceChannel13;

    AActor* FindProbeTarget(AFGPlayerController& Player, bool bSelectPanel)
    {
        APawn* Pawn = Player.GetPawn();
        const auto MatchesTarget = [bSelectPanel](const AActor* Actor)
        {
            return IsValid(Actor) && (bSelectPanel
                ? Actor->IsA<AFGBuildableLightsControlPanel>()
                : Actor->IsA<AFGBuildableLightSource>());
        };

        if (Player.IsLocalController())
        {
            if (const AFGCharacterPlayer* Character = Cast<AFGCharacterPlayer>(Pawn))
            {
                AActor* UsableActor = Character->GetBestUsableActor();
                if (MatchesTarget(UsableActor))
                {
                    return UsableActor;
                }
            }
        }

        FVector View;
        FRotator Aim;
        Player.GetPlayerViewPoint(View, Aim);
        const FVector End = View + Aim.Vector() * ProbeRange;
        const FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(LightGroupsProbe), true, Pawn);
        TArray<FHitResult> Hits;
        Player.GetWorld()->LineTraceMultiByChannel(Hits, View, End, InteractChannel, TraceParams);
        // The return value indicates a blocking hit. Overlaps are usable even when it returns false.
        for (const FHitResult& Hit : Hits)
        {
            if (AActor* Actor = Hit.GetActor(); MatchesTarget(Actor))
            {
                return Actor;
            }
        }
        return nullptr;
    }

    FString DescribeLight(const AFGBuildableLightSource& Light)
    {
        const FLightSourceControlData Data = Light.GetLightControlData();
        return FString::Printf(TEXT("slot=%d intensity=%.3f enabled=%d night-only=%d color=%s powered=%d should-be-on=%d"),
            Data.ColorSlotIndex, Data.Intensity, Light.IsLightEnabled(),
            Data.IsTimeOfDayAware, *Light.GetCurrentLightColor().ToString(), Light.HasPower(), Light.ShouldLightBeOn());
    }

    void Reply(UCommandSender& Sender, const FString& Message)
    {
        UE_LOG(LogLightGroupsProbe, Display, TEXT("%s"), *Message);
        Sender.SendChatMessage(Message);
    }
}

ALightGroupsProbeCommand::ALightGroupsProbeCommand()
{
    bOnlyUsableByPlayer = true;
    CommandName = TEXT("lgprobe");
    Usage = FText::FromString(TEXT("/lgprobe panel|inspect|group-a|group-b|unassign|panel-priority|group-priority|handoff"));
}

ALightGroupsProbeCommand* ALightGroupsProbeCommand::Find(UWorld& World)
{
    USubsystemActorManager* Subsystems = World.GetSubsystem<USubsystemActorManager>();
    AChatCommandSubsystem* Commands = Subsystems ? Subsystems->GetSubsystemActor<AChatCommandSubsystem>() : nullptr;
    return Commands ? Cast<ALightGroupsProbeCommand>(Commands->FindCommandByName(TEXT("lgprobe"))) : nullptr;
}

void ALightGroupsProbeCommand::TrackPanel(AFGBuildableLightsControlPanel& LightPanel)
{
    KnownPanels.Add(&LightPanel);
    LightPanel.mOnControlledBuildablesChanged.AddUniqueDynamic(this, &ALightGroupsProbeCommand::OnCoverageChanged);
    LightPanel.OnEndPlay.AddUniqueDynamic(this, &ALightGroupsProbeCommand::OnPanelEnded);
}

void ALightGroupsProbeCommand::RestoreLoadedMemberships()
{
    ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*GetWorld());
    if (!State || !State->CanEditSavedState())
    {
        return;
    }

    if (USessionSettingsManager* Settings = GetWorld()->GetSubsystem<USessionSettingsManager>();
        Settings && Settings->FindUserSetting(ULightGroupsSaveSettings::PriorityId))
    {
        // The probe's save actor also carries the choice in saves predating the menu.
        const int32 SavedPriority = State->IsPanelPriority()
            ? ULightGroupsSaveSettings::PanelPriority : ULightGroupsSaveSettings::GroupPriority;
        if (Settings->GetIntOptionValue(ULightGroupsSaveSettings::PriorityId) != SavedPriority)
        {
            Settings->ForceSetOptionValue(ULightGroupsSaveSettings::PriorityId, FVariant(SavedPriority), this);
        }
        Settings->SubscribeToOptionUpdate(ULightGroupsSaveSettings::PriorityId,
            FOnOptionUpdated::CreateUObject(this, &ALightGroupsProbeCommand::OnControlPriorityChanged));
        UE_LOG(LogLightGroupsProbe, Display, TEXT("Mod Savegame Settings control priority initialized: %s"),
            State->IsPanelPriority() ? TEXT("panel") : TEXT("group"));
    }

    TArray<FString> FixturePaths;
    State->GetMemberships().GetKeys(FixturePaths);
    for (const FString& Path : FixturePaths)
    {
        if (AFGBuildableLightSource* Light = FindObject<AFGBuildableLightSource>(nullptr, *Path))
        {
            RestoreFixtureMembership(*Light);
        }
    }
}

void ALightGroupsProbeCommand::OnControlPriorityChanged(FString, FVariant Value)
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
    if (State && State->CanEditSavedState() && State->IsPanelPriority() != bNewPanelPriority)
    {
        State->SetPanelPriority(bNewPanelPriority);
        RecheckAssignments();
        UE_LOG(LogLightGroupsProbe, Display, TEXT("Mod Savegame Settings applied control priority: %s"),
            bNewPanelPriority ? TEXT("panel") : TEXT("group"));
    }
}

void ALightGroupsProbeCommand::QueueFixtureRestore(AFGBuildableLightSource& Light)
{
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

void ALightGroupsProbeCommand::RestoreFixtureMembership(AFGBuildableLightSource& Light)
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
        UE_LOG(LogLightGroupsProbe, Display, TEXT("Restored fixture membership: %s; %s"), *Light.GetPathName(), *DescribeAssignment(Light));
    }
}

void ALightGroupsProbeCommand::ForgetLight(AFGBuildableLightSource& Light, EEndPlayReason::Type Reason)
{
    if (InspectedLights.Remove(&Light))
    {
        UE_LOG(LogLightGroupsProbe, Display, TEXT("Fixture identity EndPlay: %s at %s reason=%s dismantled=%d"),
            *Light.GetPathName(), *Light.GetActorLocation().ToString(), *UEnum::GetValueAsString(Reason), Light.GetIsDismantled());
    }
    Members.Remove(&Light);
    if (Reason == EEndPlayReason::Destroyed && Light.GetIsDismantled())
    {
        if (ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*GetWorld()))
        {
            State->SetMembership(Light.GetPathName(), {});
        }
    }
}

void ALightGroupsProbeCommand::OnPanelEnded(AActor* Actor, EEndPlayReason::Type Reason)
{
    KnownPanels.Remove(Cast<AFGBuildableLightsControlPanel>(Actor));
    if (Reason == EEndPlayReason::Destroyed)
    {
        RecheckAssignments();
    }
}

bool ALightGroupsProbeCommand::BlocksNativeEdit(AFGBuildableLightSource& Light) const
{
    const FMember* Member = Members.Find(&Light);
    return ApplyingLight.Get() != &Light && Member && Member->bGroupApplied;
}

int32 ALightGroupsProbeCommand::GetAssignedGroup(AFGBuildableLightSource& Light) const
{
    const FMember* Member = Members.Find(&Light);
    return Member ? Member->GroupId : 0;
}

const TMap<int32, FLightGroupsSavedGroup>& ALightGroupsProbeCommand::GetGroups() const
{
    if (ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*GetWorld()))
    {
        return State->GetGroups();
    }
    return ALightGroupsProbeState::DefaultGroups();
}

bool ALightGroupsProbeCommand::AssignGroup(AFGBuildableLightSource& Light, int32 GroupId)
{
    if (!HasAuthority() || Light.GetWorld() != GetWorld() || Light.GetIsDismantled()
        || (GroupId != 0 && !GetGroups().Contains(GroupId)))
    {
        return false;
    }
    if (GetNetMode() == NM_Standalone)
    {
        const ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*GetWorld());
        if (!State || !State->CanEditSavedState())
        {
            return false;
        }
        RestoreFixtureMembership(Light);
    }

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
    UE_LOG(LogLightGroupsProbe, Display, TEXT("Fixture group changed: %s | before [%s] | after [%s; %s]"),
        *Light.GetPathName(), *Before, *DescribeAssignment(Light), *DescribeLight(Light));
    LightGroupsProbe::OnLightChanged.Broadcast(Light);
    return true;
}

bool ALightGroupsProbeCommand::SaveGroup(int32& GroupId, FLightGroupsSavedGroup Group, FText& Error)
{
    ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*GetWorld());
    if (!State || !State->SaveGroup(GroupId, MoveTemp(Group), Error))
    {
        return false;
    }
    for (auto& Entry : Members)
    {
        if (AFGBuildableLightSource* Light = Entry.Key.Get(); Light && Entry.Value.GroupId == GroupId && !Light->GetIsDismantled())
        {
            Reconcile(*Light, Entry.Value);
            LightGroupsProbe::OnLightChanged.Broadcast(*Light);
        }
    }
    return true;
}

int32 ALightGroupsProbeCommand::CountAssignedLights(int32 GroupId) const
{
    const ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*GetWorld());
    int32 Count = 0;
    if (State && GroupId > 0)
    {
        for (const auto& Entry : State->GetMemberships())
        {
            if (Entry.Value.GroupId == GroupId)
            {
                ++Count;
            }
        }
    }
    return Count;
}

bool ALightGroupsProbeCommand::DeleteGroup(int32 GroupId)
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

FText ALightGroupsProbeCommand::GetControllingGroupName(AFGBuildableLightSource& Light) const
{
    const FMember* Member = Members.Find(&Light);
    if (!Member || !Member->bGroupApplied)
    {
        return FText::GetEmpty();
    }
    const FLightGroupsSavedGroup* Group = GetGroups().Find(Member->GroupId);
    return Group ? FText::FromString(Group->Name) : FText::GetEmpty();
}

bool ALightGroupsProbeCommand::IsPanelPriority() const
{
    if (GetNetMode() == NM_Standalone)
    {
        const ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*GetWorld());
        return !State || !State->CanEditSavedState() || State->IsPanelPriority();
    }
    return bSessionPanelPriority;
}

FString ALightGroupsProbeCommand::DescribeAssignment(AFGBuildableLightSource& Light) const
{
    const FMember* Member = Members.Find(&Light);
    const TCHAR* Priority = IsPanelPriority() ? TEXT("Panel priority") : TEXT("Group priority");
    const FLightGroupsSavedGroup* Group = Member ? GetGroups().Find(Member->GroupId) : nullptr;
    if (!Group)
    {
        return FString::Printf(TEXT("Unassigned   |   %s"), Priority);
    }
    return FString::Printf(TEXT("Group: %s   |   Source: %s   |   %s"),
        *Group->Name,
        Member->bGroupApplied ? TEXT("Light Group") : TEXT("Vanilla controls"), Priority);
}

void ALightGroupsProbeCommand::ApplyPanel(AFGBuildableLightSource& Light, AFGBuildableLightsControlPanel& LightPanel)
{
    Light.SetLightControlData(LightPanel.GetLightControlData());
    Light.SetLightEnabled(LightPanel.IsLightEnabled());
}

void ALightGroupsProbeCommand::Reconcile(AFGBuildableLightSource& Light, FMember& Member)
{
    AFGBuildableLightsControlPanel* CoveringPanel = nullptr;
    bool bMultiplePanels = false;
    for (const TWeakObjectPtr<AFGBuildableLightsControlPanel>& Entry : KnownPanels)
    {
        AFGBuildableLightsControlPanel* Candidate = Entry.Get();
        if (Candidate && !Candidate->GetIsDismantled()
            && Candidate->GetControlledBuildables(AFGBuildableLightSource::StaticClass()).Contains(&Light))
        {
            bMultiplePanels |= CoveringPanel != nullptr;
            CoveringPanel = Candidate;
        }
    }

    const bool bHadGroup = Member.bGroupApplied;
    const FLightGroupsSavedGroup* Group = GetGroups().Find(Member.GroupId);
    Member.bGroupApplied = Group && (!IsPanelPriority() || !CoveringPanel);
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
        if (CoveringPanel && !bMultiplePanels)
        {
            ApplyPanel(Light, *CoveringPanel);
        }
        else if (!CoveringPanel)
        {
            const AFGBuildableLightSource* Defaults = Light.GetClass()->GetDefaultObject<AFGBuildableLightSource>();
            Light.SetLightControlData(Defaults->GetLightControlData());
            Light.SetLightEnabled(Defaults->IsLightEnabled());
        }
        // Overlapping coverage is left to the next native panel application.
    }
    if (ALightGroupsProbeState* State = ALightGroupsProbeState::Find(*GetWorld()))
    {
        State->SetMembership(Light.GetPathName(), Member);
    }
}

void ALightGroupsProbeCommand::RecheckAssignments()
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

void ALightGroupsProbeCommand::OnCoverageChanged()
{
    RecheckAssignments();
    if (AFGBuildableLightsControlPanel* SelectedPanel = Panel.Get())
    {
        const TArray<AFGBuildable*> Covered = SelectedPanel->GetControlledBuildables(AFGBuildableLightSource::StaticClass());
        UE_LOG(LogLightGroupsProbe, Display, TEXT("Coverage: %d light(s) from %s"), Covered.Num(), *SelectedPanel->GetPathName());
        for (const AFGBuildable* Light : Covered)
        {
            UE_LOG(LogLightGroupsProbe, Display, TEXT("Coverage member: %s"), *GetPathNameSafe(Light));
        }
    }
}

EExecutionStatus ALightGroupsProbeCommand::ExecuteCommand_Implementation(UCommandSender* Sender,
    const TArray<FString>& Arguments, const FString&)
{
    if (!Sender || GetNetMode() != NM_Standalone)
    {
        return EExecutionStatus::UNCOMPLETED;
    }
    if (Arguments.Num() != 1)
    {
        PrintCommandUsage(Sender);
        return EExecutionStatus::BAD_ARGUMENTS;
    }

    AFGPlayerController* Player = Sender->GetPlayer();
    if (!Player || !Player->GetPawn() || !HasAuthority())
    {
        return EExecutionStatus::UNCOMPLETED;
    }

    const FString Operation = Arguments[0].ToLower();
    AActor* Target = FindProbeTarget(*Player, Operation == TEXT("panel"));
    const EExecutionStatus Result = ExecuteOnTarget(Operation, Target, [Sender](const FString& Message)
    {
        Reply(*Sender, Message);
    });
    if (Result == EExecutionStatus::BAD_ARGUMENTS)
    {
        PrintCommandUsage(Sender);
    }
    if (IsValid(Target) && Target->IsA<AFGBuildableLightSource>() && Result != EExecutionStatus::BAD_ARGUMENTS)
    {
        Reply(*Sender, Target->GetPathName());
    }
    return Result;
}

EExecutionStatus ALightGroupsProbeCommand::ExecuteOnTarget(const FString& Operation, AActor* Target,
    TFunctionRef<void(const FString&)> Reply)
{
    if (!HasAuthority() || (IsValid(Target) && Target->GetWorld() != GetWorld()))
    {
        return EExecutionStatus::UNCOMPLETED;
    }

    if (Operation == TEXT("panel"))
    {
        AFGBuildableLightsControlPanel* SelectedPanel = Cast<AFGBuildableLightsControlPanel>(Target);
        if (!IsValid(SelectedPanel) || SelectedPanel->GetIsDismantled())
        {
            Reply(TEXT("Choose a vanilla Lights Control Panel."));
            return EExecutionStatus::UNCOMPLETED;
        }
        Panel = SelectedPanel;
        TrackPanel(*SelectedPanel);
        OnCoverageChanged();
        const int32 Count = SelectedPanel->GetControlledBuildables(AFGBuildableLightSource::StaticClass()).Num();
        Reply(FString::Printf(TEXT("Panel selected. Connected lights: %d."), Count));
        return EExecutionStatus::COMPLETED;
    }

    AFGBuildableLightSource* Light = Cast<AFGBuildableLightSource>(Target);
    if (!IsValid(Light) || Light->GetIsDismantled())
    {
        Reply(TEXT("No vanilla factory light selected. Aim at the fixture's base or pole."));
        return EExecutionStatus::UNCOMPLETED;
    }

    const bool bAssign = Operation == TEXT("group-a") || Operation == TEXT("group-b");
    const bool bUnassign = Operation == TEXT("unassign");
    const bool bChangePriority = Operation == TEXT("panel-priority") || Operation == TEXT("group-priority");
    if (bChangePriority && GetNetMode() == NM_Standalone)
    {
        Reply(TEXT("Set Control Priority in Mod Savegame Settings > Light Groups."));
        return EExecutionStatus::UNCOMPLETED;
    }
    if (bAssign || bUnassign)
    {
        const int32 GroupId = bUnassign ? 0 : (Operation == TEXT("group-a") ? 1 : 2);
        if (!AssignGroup(*Light, GroupId))
        {
            Reply(TEXT("The selected Light Group is unavailable in this world."));
            return EExecutionStatus::UNCOMPLETED;
        }
    }
    else if (bChangePriority)
    {
        bSessionPanelPriority = Operation == TEXT("panel-priority");
        RecheckAssignments();
    }
    else if (Operation == TEXT("handoff"))
    {
        AFGBuildableLightsControlPanel* SelectedPanel = Panel.Get();
        if (!SelectedPanel || !SelectedPanel->GetControlledBuildables(AFGBuildableLightSource::StaticClass()).Contains(Light))
        {
            Reply(TEXT("Select the covering Lights Control Panel first."));
            return EExecutionStatus::UNCOMPLETED;
        }
        if (BlocksNativeEdit(*Light))
        {
            Reply(TEXT("The group currently controls this light."));
            return EExecutionStatus::UNCOMPLETED;
        }
        const FLightSourceControlData PanelData = SelectedPanel->GetLightControlData();
        const bool bPanelEnabled = SelectedPanel->IsLightEnabled();
        ApplyPanel(*Light, *SelectedPanel);
        const FLightSourceControlData Actual = Light->GetLightControlData();
        const bool bMatches = Actual.ColorSlotIndex == PanelData.ColorSlotIndex
            && FMath::IsNearlyEqual(Actual.Intensity, PanelData.Intensity)
            && Actual.IsTimeOfDayAware == PanelData.IsTimeOfDayAware && Light->IsLightEnabled() == bPanelEnabled;
        Reply(bMatches ? TEXT("Native fields match the unchanged panel.") : TEXT("Native fields differ from the panel."));
        Reply(DescribeLight(*Light));
        return bMatches ? EExecutionStatus::COMPLETED : EExecutionStatus::UNCOMPLETED;
    }
    else if (Operation == TEXT("inspect"))
    {
        if (GetNetMode() == NM_Standalone)
        {
            InspectedLights.Add(Light);
        }
        UE_LOG(LogLightGroupsProbe, Display, TEXT("Fixture identity inspected: %s at %s"),
            *Light->GetPathName(), *Light->GetActorLocation().ToString());
        Reply(FString::Printf(TEXT("Fixture ID: %s"), *Light->GetName()));
    }
    else
    {
        return EExecutionStatus::BAD_ARGUMENTS;
    }

    Reply(DescribeLight(*Light));
    return EExecutionStatus::COMPLETED;
}
