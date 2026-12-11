# Importing Clip Studio Paint brushes

Use **Brushes → Import brushes** and select a `.sut` or compatible `.sutg`.
Vertexa imports these as editable presets, not as Clip Studio's painting engine.
Size, opacity, pressure-to-size curves, stabilizer, and some image/dual-tip behavior
translate. Attached tips are read from the bundled preview image; if the named
material isn't present, Vertexa keeps a vector tip rather than substituting a
different brush's image. CSP paper textures, spray, paint mixing, per-dab flow,
and some dynamics aren't imported. A notice identifies a conversion limitation.

For a brush with a permitted high-resolution tip image, import that image with
**Brush settings → Tip image → Import** and use it in place of the imported
thumbnail. Consult the brush author's license before sharing a converted preset
or its image; a free download need not allow redistribution.

## Sharing a Vertexa preset with images

A `.vxbrush` may reference tip and texture assets by name. When an asset is not
already installed, Vertexa also looks for `<asset name>.png` next to the preset
file and imports it with the brush. Keep the preset and PNGs together in a
folder when sharing; the preset alone does not embed the image.
