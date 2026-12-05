# Forge
A 3d Rendering software that's best at performing 3d scenes for older or bad hardware, it is a prototype of a 3d engine named forge eye

it's a small, fast Direct3D 11 renderer for developers working on weak hardware. It picks your strongest GPU, renders at an adaptive internal resolution, and measures real GPU time to hold your target fps.

# Files

main.cpp (renderer and shaders), scene.h (the demo scene), gmath.h (math and culling), loaders.h (model import), CMakeLists.txt.
Keep the four source files in the same folder.

# Build

Command line (no CMake tools needed): open "x64 Native Tools Command Prompt for VS", cd /d into this folder, then:

cl /std:c++17 /O2 /EHsc main.cpp /Fe:forge.exe

Visual Studio CMake: File > Open > Folder, set x64-Release, Build All.

# What is in the scene

• A torus knot centerpiece (or an imported model) on a polished stone floor with mip-mapped, anisotropic tiles.
• Three walls along the back: plain plaster, brushed metal with panel seams and a blurred real reflection, and a real mirror. The reflection is drawn at full resolution, only inside the wall's screen rectangle, and only when you are in front of the wall.
• Five marble pedestals in an arc, one per particle effect, left to right: fire, smoke, fountain, snow, fireflies.
• Marble pillars, spheres and boxes, with 4x MSAA, soft shadows and PBR lighting.

# Controls

• W A S D move, Q / E down / up, Shift 3x faster, mouse wheel = move speed, hold left mouse and drag to look, R reset camera.
• Arrow keys move the sun (left/right = direction, up/down = height). Low sun gives long, orange shadows.
• 1 shadows, 2 surface grain, 3 auto resolution, 4 target fps (30, 60, 90, 120, 144), 5 (or V) vsync.
• 6 mirror on/off, 7 MSAA 4x on/off, 8 back-face culling on/off (press it if the scene ever looks inside-out).
• P particle amount: off, 25%, 50%, 100%, 200%, 400%. 9 particle layer quality (50%, 75%, 100% of the scene resolution). O more props (stress test). [ and ] render scale.
• 4 target fps. The default is now 120: the renderer lowers its internal resolution as needed to hold it.
• X remove the imported model. Esc quits.

# Performance notes

• The shadow map is drawn once and reused until the sun moves or the scene changes.
• The mirror pass is skipped when the walls are off screen or you are behind them.
• Particles are drawn into a smaller layer without MSAA, effects outside the view are skipped, and tiny far particles are kept at a minimum size so they do not flicker.
• Back-face culling and a depth pre-pass avoid shading hidden surfaces.

# Importing models

Drag a file onto the window, or run forge.exe path\to\model.glb.
Supported: .obj (+ .mtl colors), .glb / .gltf, .stl. Not supported yet: textures, animation, .blend, .fbx.
From Blender: File > Export > glTF 2.0, format glTF Binary (.glb).

# Options

forge.exe S K width height adapterIndex [model] (all optional). Knot triangles = S x K x 2; default 300 250 1280 720.

# If something fails

The console window prints the failing line or shader error.
please report it to me immediately through git feedback or through my DC server bug forum.

# Feedback and opinions 

you could give feedback and opinions on forge for us to improve the system, currently I cannot take any feedback at the moment due to technical difficulties where my laptop was busted, I would keep every feedback on note for later update.

# Support

join our Patreon for latest demo build release and much more details announcement, or support us by giving us donations, this would help me buy the essential and better tools for the development of forge and motivated me to work.

# Links

- Discord : https://discord.gg/n5VtdjQBH2
- Patreon : https://www.patreon.com/c/Mr_Adam_dev_v3141
- Donation :
