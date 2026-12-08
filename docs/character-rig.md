# Character Rig prototype

This is a forward-kinematics cut-out rig, on the **main scene**. It does not import Moho
projects. The drawing and the rig's setup transforms stay separate from the animated pose.

Try **Help > Character Rig Demo** (or launch with `--rig-demo`). Mika is assembled out of
editable vector layers. She can wave, tilt her head and blink. The blink deliberately uses
two ordinary drawing keys; it isn't yet a dedicated Switch layer.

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
- [Bone tools](https://www.lostmarble.com/moho/manual/bone_tools.html): Moho distinguishes setup
  from animation and allows multiple binding styles. This prototype adds only rigid binding
  and FK. Next steps are rest editing, reparenting, IK targets, and bindings that bend artwork.
- [Switch layers](https://www.lostmarble.com/moho/manual/switch_layers.html): next facial feature
  should switch separately drawn eyes, mouths, hands and head views per key. It's better to
  preserve hand-drawn silhouettes than stretch a flat face sideways.
- [Smart Bones and Vitruvian Bones](https://moho.lostmarble.com/pages/features): bend correction
  and angle-driven facial actions are distinct from FK. The useful order here is Switch layers,
  correctives and then deformable meshes. The demo currently shows hard art swaps and
  separately animated hair, not those advanced features.

## Smoke test

Open the demo, play it, move to frame 12 and tweak the forearm in Pose. At frame 1 the initial
art should not move. Save a copy and reopen it in the rig build; the skeleton, binding and pose
should match. On a new document, add a root and a child, bind a drawn layer to the child and
rotate the root. The layer should follow. Undo once to restore the previous pose.
