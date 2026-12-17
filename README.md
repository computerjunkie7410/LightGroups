# Light Groups

Create logical groups of factory lights and control them together, regardless of how they're wired.

## Features

- Each group has seven color presets. Lights under group control use the group's selected color, brightness, Night Only, and Standby.
- Vanilla Lights Control Panels still work. Control Priority decides what controls a grouped light that is also covered by a panel.
- Sample a light with the middle mouse button to place another in the same group. **Copy Settings** and **Paste Settings** also transfer group assignments.
- Configure wall-mounted flood lights and ceiling lights directly, even without a Lights Control Panel.

## Getting Started

1. Build a street light, flood light tower, wall-mounted flood light, or ceiling light.
2. Target the light and use **Interact** (`E` by default) to open its configuration.
3. Select the **Light Groups** tab at the top.
4. Select **+ Add Group** and choose a color preset, brightness, **Night Only**, and **Standby**.
5. Select **Edit** on a swatch to change its color. Select **Select Color** to confirm the change in the draft.
6. Enter a group name and select **Save** to apply the draft.

   ![Light Groups tab with the group list and lighting settings](images/LightGroupPanel.png)
7. Select the light's tab at the top to return to its configuration.
8. Select the group from the **Light Group** dropdown. Select **Clear** to remove the assignment.

   ![Light configuration panel with the Light Group dropdown and Clear button](images/LightConfigurationPanel.png)

## Color Presets

New groups start with Satisfactory's factory colors. When you first load an older save, existing groups copy that world's seven colors and keep their selected slots.

Switching groups, returning to the fixture tab, or closing Configure discards unsaved changes. Unassigned lights and lights under panel control use the world's presets.

## Mod Settings

Open **Mod Savegame Settings → Light Groups → Light Control → Control Priority**. **Group Priority** is the default. **Panel Priority** lets a connected panel control a grouped light it covers. Select **Apply** to update the lights in the current session. The setting is saved with the world.
