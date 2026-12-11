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

Bones require .vxa format 7 or later. Files without bones or warp grids still save in format 6.
Use **Save As** for an experimental copy of an existing project.

## Design notes

- [Setup and binding](https://www.lostmarble.com/moho/manual/tut03/01/index.html): start with
  whole-layer binding, keep artwork in rest space, and evaluate pose transforms at render time.
- [Bone tools](https://www.lostmarble.com/moho/manual/bone_tools.html): keep rest setup separate from animation; use rigid drawing attachments and bake a simple IK drag into pose keys.
- [Adobe Animate symbol instances](https://helpx.adobe.com/animate/desktop/multimedia-and-video/symbol-instances.html): use the symbol's timeline for hand-drawn variants and switch frames per instance.
- [Smart Bones and Vitruvian Bones](https://moho.lostmarble.com/pages/features): the angle-driven Warp described below is supported; weighted deformation is not.

## Smoke test

Open the demo, play it, move to frame 12 and tweak the forearm in Pose. At frame 1 the initial
art should not move. Save a copy and reopen it in the rig build; the skeleton, binding and pose
should match. On a new document, add a root and a child, bind a drawn layer to the child and
rotate the root. The layer should follow. Undo once to restore the previous pose.

## Drawings inside Graphic symbols (eyes, mouth, hands)

This uses normal Graphic symbols, following [Adobe Animate's Frame Picker](https://helpx.adobe.com/animate/desktop/multimedia-and-video/symbol-instances.html#framepicker). Each drawing lives on a key on the **symbol's own timeline**. F8 makes a Graphic symbol from selected art. Double-click it to edit the frame currently playing; use the timeline to add drawings, and name their keys under Properties → Label. Keep the artwork aligned to the same point inside the symbol (for example the wrist).

On the **parent timeline**, stop playback, choose **V**, click the instance, and open **Properties → Frame Picker**. Click a drawing preview to hold that frame. With **Auto Key** on, the switch starts at the playhead and does not change previous frames or restart other looping/once-only Graphics on that layer. Turn Auto Key off to edit the whole current exposure. Auto Key deliberately does not split a tween; choose a tween key or turn it off. A symbol can be used by multiple instances without synchronizing their choices. The existing Loop and Play once modes are unchanged.

The sample's eyes blink at frames 19–21, the mouth opens at 15–23, and the hand closes at 33–41. All three are independently editable Graphic symbols, each with named choices.

## Edit bones and set poses

- **M → Setup:** select a bone and drag its joint or tip. A connected child follows the edited tip; unattached children preserve their rest locations during tip edits. Before adding pose keys, use **Change parent** in the Rig panel. This preserves bone positions and layer bindings, and will not let you make a cycle.
- **M → IK Pose:** drag the lower bone of a two-bone chain to place its tip (drag the forearm in the demo; **Shift** flips the elbow). The result keys the two bones in one undo step. Without a pin, this drag bakes the pose; see Persistent IK below for a hand or foot lock.
- **Key whole pose** snapshots all bones at this frame. **Key whole rest pose** is a quick way to get the rest pose at a new frame.

The bones use rigid layer binding. Warp (below) adds non-destructive layer deformation, without weighted binding. Its optional bone-angle correction is described below.

## Warp Deformer

Vertexa's Warp is a small editable control grid inspired by [Cubism's Warp Deformer](https://docs.live2d.com/en/cubism-editor-manual/making-and-placement-of-warp-deformer/), not an ArtMesh editor. It bends an entire scene artwork layer, including the contents of a Graphic symbol. The source remains editable and its Frame Picker still works. If the layer is bound to a bone, the grid follows its pose.

1. Choose a visible, unlocked artwork layer. Go to **M → Warp** and click **Fit grid to artwork**, or draw a rectangle over the area on stage.
2. Scrub to a new frame and drag a grid point. A turquoise key appears on the ruler. The 3×3 controls interpolate smoothly in space and linearly over time. Outside the cage the effect fades away. Hold **Shift** to drag along one axis.
3. **Key neutral shape** returns the artwork to its original shape at that frame. Remove a key or the whole grid in the panel. Undo restores one drag or panel action at a time.
4. Playback and scene exports show the warp. Normal drawing tools still work on the underlying art in rest space.

In **Help → Character Rig Demo**, choose the **Loose side lock** layer and scrub frames **18** and **32** with Warp active. The hair bends one way and then the other as its bone rotates.

This initial implementation has one 3×3 grid per drawable scene layer. It does not import Cubism projects, nest grids, or drive deformations from Cubism-style parameters. It composites the warped layer at the current rendering resolution, so zoom out when editing near the viewport edge; art outside the render area is not available as a warp source. Documents with a grid use .vxa format **8**. Without a grid, formats 6/7 are unchanged.

## Persistent IK target

The original **IK Pose** drag still writes ordinary bone keys when no target is active. To plant a hand or foot, select the lower bone of its two-bone chain in **M → IK Pose** and choose **Pin current tip**. A purple diamond appears in scene space. Move the body and scrub: the solver keeps the tip at the same spot even between animation keys, as long as it is in reach. Drag the diamond to animate the target itself; use **Key held position** before moving it at a later frame if you want it to stay put up to that frame. **Flip bend** changes the elbow/knee side. **Match pose and release** keeps the displayed bend and keys it as FK on the release frame. **Release to authored FK** instead returns to your existing pose keys, even when that means a jump. Both leave earlier target motion intact.

Separate chains can have separate targets, but two chains cannot share a bone. The constraint locks position, not the wrist/ankle's rotation.

## Bone-driven Warp correction

A correction is a second set of grid offsets driven by the angle of a chosen bone, not by time. It layers on top of any ordinary Warp animation. Starting from the rest angle, it ramps toward the authored correction at the signed capture angle. It also responds to an angle produced by a live IK target. This lets a sleeve change shape automatically when an elbow bends without drawing a fix on every frame. Graphic-symbol drawing swaps are unchanged.

To author one, make or select a Warp grid on the artwork layer. In **M → Pose** or **IK Pose**, select the driver bone and scrub to a bent pose. Return to **Warp**, switch from **Editing: Timeline shape** to **Editing: Bone correction**, then choose **Capture selected bone angle**. Drag the pink handles to sculpt the bend. The neutral pose stays untouched. This version supports one signed correction per layer, not a series of actions for both directions.

In the Mika demo, try frames **24–42**: the torso shifts but the wrist stays at its scene-space target. Select **Sleeve - upper arm** to see how its grid follows the forearm angle. At frame **43**, the arm returns to its normal pose track. The hair demo is unchanged.

Target tracks and active bone-driven corrections use .vxa format **9**. Projects without them still save as v6, v7, or v8 as before.

### Timeline scope

Dragging a fragment of a held drawing creates an independent exposure: editing
or clearing the copy does not change the original. Ordinary layer frame edits
(including F5) affect the selected artwork layers, not scene-level bone, IK or
Warp tracks. This is not a whole-scene retiming command.
