#include "LightGroupsDraftButton.h"

#include "LightGroupsProbeWidget.h"
#include "Styling/CoreStyle.h"
#include "UObject/UnrealType.h"

bool ULightGroupsDraftInput::Bind(UWidget& Control, FName Event, TFunction<void()> Action)
{
    const auto* Delegate = FindFProperty<FMulticastInlineDelegateProperty>(Control.GetClass(), Event);
    if (!Delegate)
    {
        return false;
    }

    DraftAction = MoveTemp(Action);
    auto& Callbacks = *Delegate->ContainerPtrToValuePtr<FMulticastScriptDelegate>(&Control);
    Callbacks.Clear();
    // The clicked control identifies the draft action. Its Blueprint event payload is unused.
    FScriptDelegate Handler;
    Handler.BindUFunction(this, GET_FUNCTION_NAME_CHECKED(ULightGroupsDraftInput, HandleClick));
    Callbacks.Add(Handler);
    return true;
}

void ULightGroupsDraftInput::HandleClick()
{
    if (DraftAction)
    {
        DraftAction();
    }
}

void ULightGroupsDraftButton::PrepareInput()
{
    SetStyle(FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder"));
    SetVisibility(ESlateVisibility::Visible);
    SetIsEnabled(true);
    OnClicked.AddUniqueDynamic(this, &ULightGroupsDraftButton::HandleClick);
}

void ULightGroupsDraftButton::BindTab(ULightGroupsProbeWidget& Widget, bool bManagerTab)
{
    Host = &Widget;
    bOpensManager = bManagerTab;
    PrepareInput();
}

void ULightGroupsDraftButton::HandleClick()
{
    if (ULightGroupsProbeWidget* Widget = Host.Get())
    {
        if (bOpensManager)
        {
            Widget->OpenManagerTab();
        }
        else
        {
            Widget->OpenFixtureTab();
        }
    }
}
