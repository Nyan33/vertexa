# Character Rig prototype

This is a 2D cut-out rig, on the **main scene**. It does not import Moho
projects. The drawing and the rig's setup transforms stay separate from the animated pose.

Try **Help > Character Rig Demo** (or launch with `--rig-demo`). Mika is assembled out of
editable vector layers. She can wave, tilt her head, blink, change mouths and close her hand. The swappable drawings are ordinary Graphic symbols.

1. Draw each moving part on a different vector layer, or import and arrange image parts on separate layers.
2. Select **Bone (M) > Add bones**. Drag from joint to tip. The selected bone is your new bone's
   parent; hold **Shift** to start a new root. Use **Setup** and click a bone to select it.
3. Choose an artwork layer in the timeline and click **Bind layer** in the rig panel.
   Binding a folder is inherited by its descendants. A child layer can bind to a different
   bone, explicitly unbind, or go back to inheriting.
4. Switch to **Pose** and move the playhead. Drag a bone to rotate it, hold **Shift** to snap, or
   **Alt** to translate. Dragging writes one pose key for that bone at the current frame. The
   rig uses shortest-arc rotation and linear translation between keys. Gold marks on the
   ruler show keys of the selected bone. **Key rest pose** adds a reset at the current frame.
5. Play the animation or export the scene as a PNG sequence. While stopped, drawing tools
   show the artwork in setup space so selection and editing remain aligned to the artwork.

Rigged .vxa files require this branch (format 7). Files without bones still save in format 6.
Use **Save As** for an experimental copy of an existing project.

## Design notes

- [Setup and binding](https://www.lostmarble.com/moho/manual/tut03/01/index.html): start with
  whole-layer binding, keep artwork in rest space, and evaluate pose transforms at render time.
- [Bone tools](https://www.lostmarble.com/moho/manual/bone_tools.html): keep rest setup separate from animation; use rigid drawing attachments and bake a simple IK drag into pose keys.
- [Adobe Animate symbol instances](https://helpx.adobe.com/animate/desktop/multimedia-and-video/symbol-instances.html): use the symbol's timeline for hand-drawn variants and switch frames per instance.
- [Smart Bones and Vitruvian Bones](https://moho.lostmarble.com/pages/features): corrective drawings and weighted deformation are future extensions, not part of this build.

## Smoke test

Open the demo, play it, move to frame 12 and tweak the forearm in Pose. At frame 1 the initial
art should not move. Save a copy and reopen it in the rig build; the skeleton, binding and pose
should match. On a new document, add a root and a child, bind a drawn layer to the child and
rotate the root. The layer should follow. Undo once to restore the previous pose.

## Drawings inside Graphic symbols (eyes, mouth, hands)

This uses normal Graphic symbols, following [Adobe Animate's Frame Picker](https://helpx.adobe.com/animate/desktop/multimedia-and-video/symbol-instances.html#framepicker). Each drawing lives on a key on the **symbol's own timeline**. F8 makes a Graphic symbol from selected art. Double-click it to edit the frame currently playing; use the timeline to add drawings, and name their keys under Properties → Label. Keep the artwork aligned to the same point inside the symbol (for example the wrist).

On the **parent timeline**, stop playback, choose **V**, click the instance, and open **Properties → Frame Picker**. Click a drawing preview to hold that frame. With **Auto Key** on, the switch starts at the playhead and does not change previous frames. Turn Auto Key off to edit the whole current exposure. Auto Key deliberately does not split a tween; choose a tween key or turn it off. A symbol can be used by multiple instances without synchronizing their choices. The existing Loop and Play once modes are unchanged.

The sample's eyes blink at frames 19–21, the mouth opens at 15–23, and the hand closes at 33–41. All three are independently editable Graphic symbols, each with named choices.

## Edit bones and set poses

- **M → Setup:** select a bone and drag its joint or tip. A connected child follows the edited tip; unattached children preserve their rest locations during tip edits. Before adding pose keys, use **Change parent** in the Rig panel. This preserves bone positions and layer bindings, and will not let you make a cycle.
- **M → IK Pose:** drag the lower bone of a two-bone chain to place its tip (drag the forearm in the demo; **Shift** flips the elbow). The result keys the two bones in one undo step. This is a pose tool, not a persistent target or foot lock between keyframes.
- **Key whole pose** snapshots all bones at this frame. **Key whole rest pose** is a quick way to get the rest pose at a new frame.

The format is unchanged from the first rig prototype. This remains a cut-out rig: it rotates/translates bound layers; it does not yet bend vector outlines with weights or run angle-driven corrective drawings.
