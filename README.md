# Light Groups

Light Groups organizes existing factory lights independently of their wiring. Use this preview in a disposable single-player save. Interact with a street light, flood light tower, wall-mounted flood light, or ceiling light and open the **Light Groups** tab beside the fixture name. Select a group from the list to edit it or choose **+ Add Group**. In the configuration pane, give the group a name, choose a shared light preset, and set brightness from 10% to 100%, on/off, and night-only mode. Choose **Save** to keep those settings.

To change a color, use **Edit** on a preset. Confirming the new color updates that preset for every light and group using it in the world. Prototype groups that used an independent color are moved to the closest existing preset.

Use the fixture's **Group** dropdown to assign a group. Select **Clear** beside it to unassign the light and leave the selection blank. When you delete a group, the confirmation shows how many lights will be unassigned. These lights return to their factory defaults or use their covering Lights Control Panel's settings. Open **Mod Savegame Settings** from the pause menu and choose **Light Groups > Control Priority** to set which source takes precedence. Groups, assignments, and control priority are stored with that world. Worlds without a saved choice start with Panel Priority.

The light window's top **Preview** orb and color bar show the fixture's effective color. On **Panel Priority**, a covered light keeps its group membership and uses the game's normal fixture and panel controls.

Middle-click a light to sample it, then place a copy to keep its group assignment. **Copy Settings** and **Paste Settings** also transfer the assignment between lights. Pasting settings from an unassigned light or from a group that has since been deleted clears the destination's group.

To inspect a light in single-player, aim at it and enter `/lgprobe inspect` in chat. Enter `/lgprobe` for the available commands.

While a group controls a fixture, the editing controls are grayed out and the active group is shown across the color presets. You can still change its assignment from Configure. The game log records the fixture's settings before and after each assignment change.

The development build targets Satisfactory 1.2.6 with Satisfactory Mod Loader 3.12.1.

The dedicated-server preview requires matching Light Groups builds on the server and the Steam client. Use the same Configure and Light Groups tabs to manage groups, assign or clear fixtures, and edit shared presets in a disposable server world. If another player saves a group while you are editing it, select the group again to load its latest settings.
