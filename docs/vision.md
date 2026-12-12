# UX

- Prioritize vertical screen space. Screens have usually much more horizontal
  screen area then vertical. Vertical screen space also has to contend with the
  window decorator and the taskbar. As a result, we want to maximize our use of
  the vertical space.

## Core Layout

- Toolbar on the left containing only icons and all items have a global
  shortcut. The rest of the screenspace will be the map.

- All other panels will be opened on top of the map.
  - Tools panel will open directly on the right of the toolbar and take up the
    full vertical space
  - Assets panel will open on the right of the screen and take up the full
    vertical space

- We will have a small bar at the bottom to contain useful information and toggles
  - snaping toggle
  - lighting toggle
  - grid toggle
  - ruler toggle
  - coord-on-cursor toggle
  - highlight toggle (highlight all items that matches the current tool/layer selection)
  - zoom switcher
  - level switcher

- Not sure where to put it
  - grid coordinate
  - display for shortcuts and controls. As an example, when placing an object,
    show the mouse wheel to rotate the object and shift-mouse-wheel for
    fine-grained rotations.

## Toolbar
- Locus: option menu, preferences, rendering toggles

- Map
  - new: sizes with predefined templates
  - open
  - save

- Generic:
  - undo/redo: might be nice to see a full history of changes to undo/redo. Bit like version control.

- Map Tools:
  - map: size, grid (size, hex/square, line-style)
  - levels: add/remove, background for each, object level
  - layers: add/remove, list objects
  - export

- Drawing Tools
  - area: extrude floor, wall, path. scatter object
  - brush
  - path
  - wall
  - object
  - text
  - lighting: controls ambient, sun/moon, sources, shadows

Not sure where to put it:
- tree view of each level where each layer has a list of all the objects and extrusions in it.

The goal is to have common options be easily accessible in the toolbar without
crowding everything. We also want to have the vast majority of tools be easily
accessible with keyboard shortcuts


# Editor

## Terms

- Map: A set of levels all saved in a single .locus file.

- Levels: A visible map that can be drawn on. Is made up of multiple layers as
  well as the global lighting settings. Will be pre-populated with a few default
  layers which can be added to or trimmed.

- Layers: Container for all the drawing primitives. Drawing order is determined
  by lower layers first and then object order within the layer. Each layer can
  be assigned a height that will become the height of all objects within the
  layer.

- Height: height in grid units of an object/path/surface

- Line: a poly line segment which may contain curves. Can be edited after being
  created. New points can be added or deleted. Curves can be added on corners to
  round them, in the middle to do a bulge or on anywhere else to do a bezier
  (cubic or quadratic). A mode can be triggered to keep all segments tangeant to
  each other (catmull-prod). If two segments intersect then they will be
  highlighted red and will give unpredictable results. Can be extruded into a
  wall or path. Not bound to a layer as it's extrusions or scatters could belong
  to different layers.

- Area: Delimited by a closed line (ring) whose surface is the area. Can be
  added or substracted from. May contain holes and islands. It's (outer/hole)
  perimeter can be extruded in walls and path. It's surface can be extruded into
  floors or used to scatter objects. Multiple operations can be applied to each
  area. Not bound to a layer as it's extrusions or scatters could belong to
  different layers.
  - Square/elipse: quick alternative for creating areas that will convert to
    lines once made.

- Path: Can be extruded on both side of the line or only on one side. The
  resulting surface will be covered by a repeating texture from the database.

- Walls: similar to path but with ends and maybe some amount of perspective. In
  theory, we can also split them with door assets. We should be able to toggle
  which side of the line gets extruded. Configured to either be infinite height
  or finite height.

- Object: Asset texture from the database. Can be rotated, scaled and
  tinted. Can be grouped into prefabs for easy reuse.

- Brush: I'm not sure what the best approach for brush tools are. We're likely
  to want different pressure point for the brush but I'd need options for how to
  do this.

- Text: Pretty straight forward but should have access to the entire systems'
  font library.


## Grid

- Grid based which can be square (default) or hexes
- Grid defines the X,Y coordinate system.
- Map is defined by having a Grid that's HxW in size.

- DungeonDraft, only defines the size of a grid square/hex during export as the
  GridPPI. We'll probably want to have that defined upfront when creating the
  map. This will allow us to provide default sizing for standard paper sizes and
  presets for things like D&D or online TTRPG tools.
  
  
## Lighting

- Ambient: enabled, tint, brightness
- sun/moon: enabled, direction, azimuth
- light source: add/remove/move, conal/circular, height, radius,
  intensity, falloff, tint, range, halo
- preferences: shadows, ao

## Export

- Create image for printing.
- Select an export folder.
- Select which level to export
- Print settings

- I tend to use engneering plans for printing (18x24, 24x36, 36x48) at 70
  GridPPI in dungeon draft. Should still allow for standard A4,A3,A2,... Should
  also allow for a large map to be split into multiple sections if it can't fit
  on a given printer size.
  
- While our primary focus is going to be print, we'll probably want to also
  export to other TTRPG tool formats. We can leave tha tin the long term todo.
  
  
## Assets

The right pane will be used to display the assets database filtered down to the
current mode. If no mode is active then the pane is invisible.

Main design goals is to make browsing thousands of assets as easy and effortless
as possible.

- Allows for searching. Will eventually want embedding indexing for smarter
  search. Until we have that, we need to do our best to make searching not suck.
- Assets should be pre-tagged so include that.
- Asset should be shown with a preview thumbnail. Hovering over the asset will
  show a full-size preview pane.
  
- Since we're going to be dealing with thousands of assets, indexing will be
  important and should not block the UI.
  
  
 
# Notes
- I think area should be the only "abstract" tool as it's the only one where
  we'll want to re-use its lines. I think, we should just be able to create
  paths and walls directly, showing them as we draw as it'll be more intuitive
  that way.
  

