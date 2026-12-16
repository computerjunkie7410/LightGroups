#include "LightGroupsRemoteCallObject.h"

#include "FGBlueprintFunctionLibrary.h"
#include "FGBuildableSubsystem.h"
#include "FGCharacterPlayer.h"
#include "FGGameState.h"
#include "FGPlayerController.h"
#include "LightGroupsRuntimeSubsystem.h"
#include "Net/UnrealNetwork.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#endif

#define LOCTEXT_NAMESPACE "LightGroupsRemote"

namespace
{
    FText CheckGroupRevision(ALightGroupsProbeState& State, int32 GroupId, int64 ExpectedRevision)
    {
        const FLightGroupsSavedGroup* Group = State.GetGroups().Find(GroupId);
        if (!Group)
        {
            return LOCTEXT("DeletedGroup", "This group was deleted. Select another group.");
        }
        if (Group->Revision != ExpectedRevision)
        {
            return LOCTEXT("StaleGroup", "This group changed. Select it again to load the latest settings before editing.");
        }
        return FText::GetEmpty();
    }

    bool SaveGroupIfCurrent(ALightGroupsProbeState& State, int32 GroupId, int64 DraftRevision,
        FText& Error, TFunctionRef<bool()> Save)
    {
        Error = GroupId == 0 ? FText::GetEmpty() : CheckGroupRevision(State, GroupId, DraftRevision);
        return Error.IsEmpty() && Save();
    }

    FText ApplyPresetIfCurrent(TConstArrayView<FLinearColor> Palette, int32 Slot, FLinearColor ExpectedColor,
        FLinearColor Color, TFunctionRef<void()> Apply)
    {
        if (Slot < 0 || Slot > 6 || !Palette.IsValidIndex(Slot)
            || !FMath::IsFinite(Color.R) || !FMath::IsFinite(Color.G) || !FMath::IsFinite(Color.B)
            || Color.GetMin() < 0.f || Color.GetMax() > 1.f || !FMath::IsFinite(Color.A))
        {
            return LOCTEXT("InvalidPreset", "The preset color could not be applied.");
        }
        if (!Palette[Slot].Equals(ExpectedColor))
        {
            return LOCTEXT("StalePreset", "This preset changed. Reopen the color picker to start from its current color.");
        }
        Apply();
        return FText::GetEmpty();
    }
}

void ULightGroupsRemoteCallObject::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ULightGroupsRemoteCallObject, bReplicated);
}

ALightGroupsRuntimeSubsystem* ULightGroupsRemoteCallObject::GetFixtureAssignmentRuntime(
    AFGBuildableLightSource* Fixture, int32 ExpectedGroupId)
{
    AFGCharacterPlayer* Character = GetOwnerPlayerCharacter();
    ALightGroupsProbeState* State = GetEditableState();
    if (!State || !IsValid(Character) || !IsValid(Fixture) || Fixture->GetWorld() != GetWorld() || Fixture->GetIsDismantled()
        || !Fixture->GetClass()->GetOutermost()->GetName().StartsWith(TEXT("/Game/FactoryGame/")))
    {
        Client_AssignmentRejected(LOCTEXT("UnavailableFixture", "This light is no longer available."));
        return nullptr;
    }
    const FBox Bounds = Fixture->GetComponentsBoundingBox();
    if (!Bounds.IsValid || Bounds.ComputeSquaredDistanceToPoint(Character->GetPawnViewLocation())
        > FMath::Square(Character->GetUseDistance()))
    {
        Client_AssignmentRejected(LOCTEXT("OutOfReach", "Move closer to the light and try again."));
        return nullptr;
    }
    if (State->GetFixtureMembership(*Fixture).GroupId != ExpectedGroupId)
    {
        Client_AssignmentRejected(LOCTEXT("StaleAssignment", "This light's assignment changed. Check its current group and try again."));
        return nullptr;
    }
    ALightGroupsRuntimeSubsystem* Runtime = ALightGroupsRuntimeSubsystem::Find(*GetWorld());
    if (!Runtime)
    {
        Client_AssignmentRejected(LOCTEXT("Unavailable", "Light Groups is unavailable in this world."));
    }
    return Runtime;
}

void ULightGroupsRemoteCallObject::Server_AssignGroup_Implementation(
    AFGBuildableLightSource* Fixture, int32 ExpectedGroupId, int32 GroupId)
{
    ALightGroupsRuntimeSubsystem* Runtime = GetFixtureAssignmentRuntime(Fixture, ExpectedGroupId);
    if (Runtime && !Runtime->AssignGroup(*Fixture, GroupId))
    {
        Client_AssignmentRejected(LOCTEXT("UnavailableGroup", "This light group is no longer available."));
    }
}

void ULightGroupsRemoteCallObject::Server_PasteLightSettings_Implementation(
    AFGBuildableLightSource* Fixture, int32 ExpectedGroupId, int32 GroupId, FLightSourceControlData ControlData)
{
    ALightGroupsRuntimeSubsystem* Runtime = GetFixtureAssignmentRuntime(Fixture, ExpectedGroupId);
    if (!Runtime)
    {
        return;
    }

    const AFGBuildableSubsystem* Buildables = AFGBuildableSubsystem::Get(GetWorld());
    if (!Buildables || ControlData.ColorSlotIndex < 0 || ControlData.ColorSlotIndex >= Buildables->GetNumBuildableLightColorSlots()
        || !FMath::IsFinite(ControlData.Intensity) || ControlData.Intensity < 0.f || ControlData.Intensity > 1.f)
    {
        Client_AssignmentRejected(LOCTEXT("InvalidClipboard", "The copied light settings are unavailable."));
        return;
    }

    Runtime->AssignCopiedGroup(*Fixture, GroupId);
    Fixture->SetLightControlData(ControlData);
}

void ULightGroupsRemoteCallObject::Client_AssignmentRejected_Implementation(const FText& Reason)
{
    AFGPlayerController* Player = GetOwnerPlayerController();
    if (Player && Player->IsLocalController() && !UFGBlueprintFunctionLibrary::HasActivePopup(Player))
    {
        UFGBlueprintFunctionLibrary::AddPopupWithCloseDelegate(Player,
            LOCTEXT("Assignment", "Light Group Assignment"), Reason, FPopupClosed());
    }
}

ALightGroupsProbeState* ULightGroupsRemoteCallObject::GetEditableState() const
{
    const AFGPlayerController* Player = GetOwnerPlayerController();
    UWorld* World = GetWorld();
    ALightGroupsProbeState* State = World && Player && Player->HasAuthority() ? ALightGroupsProbeState::Find(*World) : nullptr;
    return State && State->CanEditSavedState() ? State : nullptr;
}

void ULightGroupsRemoteCallObject::Server_SaveGroup_Implementation(
    int64 Id, int32 GroupId, const FLightGroupsSavedGroup& Draft)
{
    ALightGroupsProbeState* State = GetEditableState();
    ALightGroupsRuntimeSubsystem* Runtime = State ? ALightGroupsRuntimeSubsystem::Find(*GetWorld()) : nullptr;
    if (!Runtime)
    {
        Client_GroupOperationFinished(Id, GroupId, {}, LOCTEXT("Unavailable", "Light Groups is unavailable in this world."));
        return;
    }
    FText Error;
    if (SaveGroupIfCurrent(*State, GroupId, Draft.Revision, Error,
        [&] { return Runtime->SaveGroup(GroupId, Draft, Error); }))
    {
        Client_GroupOperationFinished(Id, GroupId, State->GetGroups().FindChecked(GroupId), FText::GetEmpty());
        return;
    }
    Client_GroupOperationFinished(Id, GroupId, {}, Error.IsEmpty() ? LOCTEXT("SaveFailed", "The group could not be saved.") : Error);
}

void ULightGroupsRemoteCallObject::Server_DeleteGroup_Implementation(
    int64 Id, int32 GroupId, int64 ExpectedRevision, int32 ExpectedCount)
{
    ALightGroupsProbeState* State = GetEditableState();
    ALightGroupsRuntimeSubsystem* Runtime = State ? ALightGroupsRuntimeSubsystem::Find(*GetWorld()) : nullptr;
    FText Error = Runtime ? CheckGroupRevision(*State, GroupId, ExpectedRevision)
        : LOCTEXT("Unavailable", "Light Groups is unavailable in this world.");
    if (Error.IsEmpty() && State->CountAssignedLights(GroupId) != ExpectedCount)
    {
        Error = LOCTEXT("StaleDeleteCount", "The number of assigned lights changed. Review the new count before deleting this group.");
    }
    if (Error.IsEmpty() && !Runtime->DeleteGroup(GroupId))
    {
        Error = LOCTEXT("DeleteFailed", "The group could not be deleted.");
    }
    Client_GroupOperationFinished(Id, GroupId, {}, Error);
}

void ULightGroupsRemoteCallObject::Server_SetPreset_Implementation(
    int64 Id, int32 Slot, FLinearColor ExpectedColor, FLinearColor Color)
{
    ALightGroupsProbeState* State = GetEditableState();
    UWorld* World = State ? GetWorld() : nullptr;
    AFGGameState* GameState = World ? World->GetGameState<AFGGameState>() : nullptr;
    const AFGBuildableSubsystem* Buildables = World ? AFGBuildableSubsystem::Get(World) : nullptr;
    const TArray<FLinearColor> Palette = GameState && Buildables
        ? Buildables->GetBuildableLightColorSlots() : TArray<FLinearColor>();
    const FText Error = ApplyPresetIfCurrent(Palette, Slot, ExpectedColor, Color,
        [&] { GameState->Server_SetBuildableLightColorSlot(static_cast<uint8>(Slot), Color); });
    Client_GroupOperationFinished(Id, 0, {}, Error);
}

void ULightGroupsRemoteCallObject::Client_GroupOperationFinished_Implementation(
    int64 Id, int32 GroupId, const FLightGroupsSavedGroup& Group, const FText& Error)
{
    OnGroupOperationFinished.Broadcast(Id, GroupId, Group, Error);
}

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLightGroupsStaleEditTest, "LightGroups.Multiplayer.StaleEdits",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLightGroupsStaleEditTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Transient test world"), World))
    {
        return false;
    }
    ON_SCOPE_EXIT { World->DestroyWorld(false); };

    ALightGroupsProbeState* State = World->SpawnActor<ALightGroupsProbeState>();
    if (!TestNotNull(TEXT("Authoritative group state"), State))
    {
        return false;
    }
    int32 GroupId = 1;
    FLightGroupsSavedGroup FirstDraft = State->GetGroups().FindChecked(GroupId);
    FLightGroupsSavedGroup SecondDraft = FirstDraft;
    FText Error;
    const auto Submit = [&](const FLightGroupsSavedGroup& Draft)
    {
        return SaveGroupIfCurrent(*State, GroupId, Draft.Revision, Error,
            [&] { return State->SaveGroup(GroupId, Draft, Error); });
    };

    FirstDraft.Name = TEXT("First editor");
    FirstDraft.Intensity = 0.75f;
    if (!TestTrue(TEXT("The first draft is accepted"), Submit(FirstDraft)))
    {
        return false;
    }
    const FLightGroupsSavedGroup Accepted = State->GetGroups().FindChecked(GroupId);
    TestTrue(TEXT("A successful save advances the revision"), Accepted.Revision > FirstDraft.Revision);

    SecondDraft.Name = TEXT("Second editor");
    SecondDraft.Intensity = 0.25f;
    TestFalse(TEXT("The second draft cannot overwrite the first"), Submit(SecondDraft));
    TestTrue(TEXT("The request returns the stale-group error"),
        Error.EqualTo(LOCTEXT("StaleGroup", "This group changed. Select it again to load the latest settings before editing.")));
    const FLightGroupsSavedGroup AfterRejection = State->GetGroups().FindChecked(GroupId);
    TestEqual(TEXT("The accepted name survives"), AfterRejection.Name, Accepted.Name);
    TestEqual(TEXT("The accepted intensity survives"), AfterRejection.Intensity, Accepted.Intensity);
    TestEqual(TEXT("The accepted revision survives"), AfterRejection.Revision, Accepted.Revision);
    TestFalse(TEXT("A delete confirmed against the old revision is rejected"),
        CheckGroupRevision(*State, GroupId, SecondDraft.Revision).IsEmpty());

    SecondDraft = AfterRejection;
    SecondDraft.Intensity = 0.50f;
    if (!TestTrue(TEXT("A fresh draft can save"), Submit(SecondDraft)))
    {
        return false;
    }
    SecondDraft = State->GetGroups().FindChecked(GroupId);
    TestTrue(TEXT("A delete confirmed against the current revision is allowed"),
        CheckGroupRevision(*State, GroupId, SecondDraft.Revision).IsEmpty());
    TestTrue(TEXT("The group can be deleted"), State->DeleteGroup(GroupId));
    TestFalse(TEXT("An open draft cannot recreate a deleted group"), Submit(SecondDraft));
    TestTrue(TEXT("The request returns the deleted-group error"),
        Error.EqualTo(LOCTEXT("DeletedGroup", "This group was deleted. Select another group.")));
    TestFalse(TEXT("The deleted group remains absent"), State->GetGroups().Contains(GroupId));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLightGroupsStalePresetTest, "LightGroups.Multiplayer.StalePreset",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLightGroupsStalePresetTest::RunTest(const FString& Parameters)
{
    constexpr int32 Slot = 6;
    TArray<FLinearColor> Palette;
    Palette.Init(FLinearColor::White, Slot + 1);
    const FLinearColor Original = Palette[Slot];
    const FLinearColor FirstColor(FColor::FromHex(TEXT("FF6C6C")));
    const FLinearColor SecondColor(FColor::FromHex(TEXT("6CFFD6")));
    int32 Writes = 0;
    const auto Submit = [&](FLinearColor Expected, FLinearColor Color)
    {
        return ApplyPresetIfCurrent(Palette, Slot, Expected, Color, [&]
        {
            Palette[Slot] = Color;
            ++Writes;
        });
    };

    TestTrue(TEXT("The first edit succeeds"), Submit(Original, FirstColor).IsEmpty());
    const FText Conflict = Submit(Original, SecondColor);
    TestTrue(TEXT("The old picker receives the stale-preset error"),
        Conflict.EqualTo(LOCTEXT("StalePreset", "This preset changed. Reopen the color picker to start from its current color.")));
    TestTrue(TEXT("The first edit survives the stale confirmation"), Palette[Slot] == FirstColor);
    TestEqual(TEXT("The stale confirmation does not call the palette writer"), Writes, 1);

    const FLinearColor ReopenedColor = Palette[Slot];
    TestTrue(TEXT("Reopening with the current color allows the edit"), Submit(ReopenedColor, SecondColor).IsEmpty());
    TestTrue(TEXT("The confirmed color is applied to the target slot"), Palette[Slot] == SecondColor);
    TestTrue(TEXT("The adjacent slot is unchanged"), Palette[Slot - 1] == FLinearColor::White);
    TestEqual(TEXT("Only accepted edits call the palette writer"), Writes, 2);
    return true;
}
#endif

#undef LOCTEXT_NAMESPACE
