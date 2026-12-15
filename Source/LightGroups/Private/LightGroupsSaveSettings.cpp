#include "LightGroupsSaveSettings.h"

#include "Engine/GameInstance.h"
#include "Registry/SessionSettingsRegistry.h"
#include "Settings/FGUserSettingApplyType.h"

#define LOCTEXT_NAMESPACE "LightGroupsSaveSettings"

ULightGroupsSettingsCategory::ULightGroupsSettingsCategory()
{
    mDisplayName = LOCTEXT("Category", "Light Groups");
}

ULightGroupsControlSettingsCategory::ULightGroupsControlSettingsCategory()
{
    mDisplayName = LOCTEXT("ControlCategory", "Light Control");
}

bool ULightGroupsSaveSettings::ShouldCreateSubsystem(UObject* Outer) const
{
    return !GIsEditor && !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

void ULightGroupsSaveSettings::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    USMLSessionSettingsRegistry* Registry = Collection.InitializeDependency<USMLSessionSettingsRegistry>();

    PrioritySetting = NewObject<USMLSessionSetting>(this);
    PrioritySetting->StrId = PriorityId;
    PrioritySetting->DisplayName = LOCTEXT("PriorityLabel", "Control Priority");
    PrioritySetting->ToolTip = LOCTEXT("PriorityHelp",
        "Panel Priority lets connected Lights Control Panels control grouped lights. Group Priority lets the assigned group control them.");
    PrioritySetting->VisibilityDisqualifiers = static_cast<int64>(ESettingVisiblityDisqualifier::USAD_NotInMainMenu
        | ESettingVisiblityDisqualifier::USAD_NotOnClient);
    PrioritySetting->ApplyType = UFGUserSettingApplyType::StaticClass();
    PrioritySetting->WidgetsToCreate.Emplace(ULightGroupsSettingsCategory::StaticClass(),
        ULightGroupsControlSettingsCategory::StaticClass(), nullptr, 0.0f);

    UFGUserSetting_IntSelector* Selector = NewObject<UFGUserSetting_IntSelector>(PrioritySetting);
    Selector->DefaultValue = PanelPriority;
    Selector->IntegerSelectionValues = {
        {LOCTEXT("PanelPriority", "Panel Priority"), PanelPriority},
        {LOCTEXT("GroupPriority", "Group Priority"), GroupPriority}
    };
    Selector->ShowAsDropdown = true;
    PrioritySetting->ValueSelector = Selector;
    Registry->RegisterSessionSetting(TEXT("LightGroups"), PrioritySetting);
}

void ULightGroupsSaveSettings::Deinitialize()
{
    if (USMLSessionSettingsRegistry* Registry = GetGameInstance()->GetSubsystem<USMLSessionSettingsRegistry>())
    {
        Registry->UnregisterSessionSetting(PrioritySetting);
    }
    Super::Deinitialize();
}

#undef LOCTEXT_NAMESPACE
