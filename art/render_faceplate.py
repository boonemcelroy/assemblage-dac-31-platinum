"""Models the Assemblage DAC faceplate in Blender and renders the plugin's panel images.

Usage: python art/render_faceplate.py <artwork.png> <output folder> [--width 2240] [--samples 192]

Needs Blender's Python module (pip install bpy) and Pillow. artwork.png comes
from make_artwork.js. Writes:
  faceplate.png   the panel as it looks powered up: XLR input and power lit
  led_lock.png    transparent overlays holding the lit LED and its glow,
  led_hdcd.png    drawn over the faceplate by the plugin
  led_phase.png
  led_mute.png
  faceplate.blend the scene, for editing in Blender

One Blender unit is 100 faceplate units; the plate is 1800 x 376 units.
"""

import argparse
import math
import os

import bpy
from PIL import Image

W, H = 1800, 376
U = 0.01
PLATE_T = 0.12  # thickness

BUTTONS = [(155, 268), (523, 268), (1303, 269), (1655, 270)]
BUTTON_R, BUTTON_HOLE_R = 18.0, 21.0
# Lit LED colours: (centre, rim)
GREEN = ((0.78, 1.0, 0.12), (0.26, 0.85, 0.0))
BLUE = ((0.55, 1.0, 1.0), (0.01, 0.30, 0.95))
LEDS = {
    "i2s": (231, 268), "st": (273, 268), "tos": (317, 268), "xlr": (360, 268),
    "bnc": (404, 268), "rca": (446, 268), "phase": (595, 268), "mute": (1231, 268),
    "deemph": (1391, 268), "lock": (1479, 268), "hdcd": (1567, 269),
}
LED_R = 6.5
POWER = (916, 269)
POWER_R = 10.0
OVERLAY_HALF = 40  # half-size of an LED overlay, faceplate units


def xy(px, py):
    """Faceplate units (origin top left, y down) to Blender units (centred, y up)."""
    return (px - W / 2) * U, (H / 2 - py) * U


def material(name, colour, roughness, metallic=0.0, specular=0.5):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*colour, 1)
    b.inputs["Roughness"].default_value = roughness
    b.inputs["Metallic"].default_value = metallic
    b.inputs["Specular IOR Level"].default_value = specular
    return m


def add_grain(m, scale, strength, distance):
    nodes, links = m.node_tree.nodes, m.node_tree.links
    coord = nodes.new("ShaderNodeTexCoord")
    noise = nodes.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value = scale
    noise.inputs["Detail"].default_value = 3
    bump = nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = strength
    bump.inputs["Distance"].default_value = distance
    links.new(coord.outputs["Object"], noise.inputs["Vector"])
    links.new(noise.outputs["Fac"], bump.inputs["Height"])
    links.new(bump.outputs["Normal"], nodes["Principled BSDF"].inputs["Normal"])
    return noise


def plate_material(artwork):
    m = material("Black anodised aluminium", (0.008, 0.008, 0.009), 0.55, specular=0.16)
    nodes, links = m.node_tree.nodes, m.node_tree.links
    bsdf = nodes["Principled BSDF"]
    noise = add_grain(m, 34, 0.35, 0.004)

    # Bead-blasted speckle in the anodising
    ramp = nodes.new("ShaderNodeMapRange")
    ramp.inputs["From Min"].default_value = 0.3
    ramp.inputs["From Max"].default_value = 0.7
    ramp.inputs["To Min"].default_value = 0.004
    ramp.inputs["To Max"].default_value = 0.013
    links.new(noise.outputs["Fac"], ramp.inputs["Value"])

    # White silkscreen, projected from the front
    coord = nodes.new("ShaderNodeTexCoord")
    mapping = nodes.new("ShaderNodeMapping")
    mapping.inputs["Location"].default_value = (0.5, 0.5, 0)
    mapping.inputs["Scale"].default_value = (1 / (W * U), 1 / (H * U), 1)
    image = nodes.new("ShaderNodeTexImage")
    image.image = bpy.data.images.load(os.path.abspath(artwork))
    image.image.colorspace_settings.name = "Non-Color"
    image.extension = "CLIP"
    mix = nodes.new("ShaderNodeMix")
    mix.data_type = "RGBA"
    a_in = next(i for i in mix.inputs if i.name == "A" and i.type == "RGBA")
    b_in = next(i for i in mix.inputs if i.name == "B" and i.type == "RGBA")
    b_in.default_value = (0.88, 0.88, 0.86, 1)
    result = next(o for o in mix.outputs if o.type == "RGBA")
    links.new(coord.outputs["Object"], mapping.inputs["Vector"])
    links.new(mapping.outputs["Vector"], image.inputs["Vector"])
    links.new(image.outputs["Color"], mix.inputs["Factor"])
    links.new(ramp.outputs["Result"], a_in)
    links.new(result, bsdf.inputs["Base Color"])
    return m


def rounded_plate(top_r=4, bottom_r=14, steps=12):
    """Outline of the plate: nearly square top corners, rounded bottom corners."""
    points = []
    for cx, cy, r, start in [
        (W - top_r, top_r, top_r, 0), (top_r, top_r, top_r, 90),
        (bottom_r, H - bottom_r, bottom_r, 180), (W - bottom_r, H - bottom_r, bottom_r, 270),
    ]:
        for i in range(steps + 1):
            a = math.radians(start + 90 * i / steps)
            points.append(xy(cx + r * math.cos(a), cy - r * math.sin(a)))
    n = len(points)
    verts = [(x, y, 0) for x, y in points] + [(x, y, -PLATE_T) for x, y in points]
    faces = [tuple(range(n)), tuple(reversed(range(n, 2 * n)))]
    faces += [(i, i + n, (i + 1) % n + n, (i + 1) % n) for i in range(n)]
    mesh = bpy.data.meshes.new("Faceplate")
    mesh.from_pydata(verts, [], faces)
    obj = bpy.data.objects.new("Faceplate", mesh)
    bpy.context.collection.objects.link(obj)
    return obj


def cylinder(name, centre, radius, z_top, depth, mat=None, bevel=0.0):
    x, y = xy(*centre)
    bpy.ops.mesh.primitive_cylinder_add(vertices=96, radius=radius * U, depth=depth, location=(x, y, z_top - depth / 2))
    obj = bpy.context.object
    obj.name = name
    if mat:
        obj.data.materials.append(mat)
    if bevel:
        mod = obj.modifiers.new("Bevel", "BEVEL")
        mod.width, mod.segments, mod.limit_method = bevel, 5, "ANGLE"
        bpy.ops.object.shade_smooth_by_angle()
    return obj


def dome(name, centre, radius, mat, height):
    x, y = xy(*centre)
    bpy.ops.mesh.primitive_uv_sphere_add(segments=64, ring_count=32, radius=1, location=(x, y, -0.03))
    obj = bpy.context.object
    obj.name = name
    obj.scale = (radius * U, radius * U, height)
    obj.data.materials.append(mat)
    bpy.ops.object.shade_smooth()
    return obj


def area_light(name, location, size, energy, colour=(1, 1, 1)):
    bpy.ops.object.light_add(type="AREA", location=location)
    light = bpy.context.object
    light.name = name
    light.data.shape = "RECTANGLE"
    light.data.size, light.data.size_y = size
    light.data.energy = energy
    light.data.color = colour
    direction = -light.location
    light.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()


def led_material(name):
    return material(f"LED {name}", (0.20, 0.22, 0.21), 0.30)


def light_led(name, colours, spill):
    """Lights an LED: bright centre, coloured rim, and light spilling onto the plate."""
    tree = bpy.data.materials[f"LED {name}"].node_tree
    bsdf = tree.nodes["Principled BSDF"]
    facing = tree.nodes.new("ShaderNodeLayerWeight")
    ramp = tree.nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].color = (*colours[0], 1)
    ramp.color_ramp.elements[1].color = (*colours[1], 1)
    ramp.color_ramp.elements[1].position = 0.6
    tree.links.new(facing.outputs["Facing"], ramp.inputs["Fac"])
    tree.links.new(ramp.outputs["Color"], bsdf.inputs["Emission Color"])
    bsdf.inputs["Emission Strength"].default_value = 1.0
    bsdf.inputs["Base Color"].default_value = (0.02, 0.02, 0.02, 1)
    x, y, _ = bpy.data.objects[f"LED {name}"].location
    bpy.ops.object.light_add(type="POINT", location=(x, y, 0.16))
    lamp = bpy.context.object
    lamp.name = f"Glow {name}"
    lamp.data.energy, lamp.data.color, lamp.data.shadow_soft_size = spill, colours[1], 0.03
    lamp.visible_camera = False


def build(artwork):
    bpy.ops.wm.read_factory_settings(use_empty=True)

    plate = rounded_plate()
    plate.data.materials.append(plate_material(artwork))

    # Drill the button and LED holes
    drills = [(c, BUTTON_HOLE_R) for c in BUTTONS] + [(c, LED_R + 1.0) for c in LEDS.values()] + [(POWER, POWER_R + 1.3)]
    for i, (centre, radius) in enumerate(drills):
        drill = cylinder(f"Drill {i}", centre, radius, 0.5, 1.5)
        mod = plate.modifiers.new(f"Hole {i}", "BOOLEAN")
        mod.operation, mod.object, mod.solver = "DIFFERENCE", drill, "EXACT"
        drill.hide_render = drill.hide_viewport = True
    edge = plate.modifiers.new("Edge", "BEVEL")
    edge.width, edge.segments, edge.limit_method = 0.012, 3, "ANGLE"

    # Black chassis behind the plate
    bpy.ops.mesh.primitive_plane_add(size=1, location=(0, 0, -PLATE_T - 0.05))
    bpy.context.object.name = "Chassis"
    bpy.context.object.scale = (W * U * 1.2, H * U * 1.6, 1)
    bpy.context.object.data.materials.append(material("Void", (0.002, 0.002, 0.002), 0.9, specular=0.0))

    button = material("Black button", (0.007, 0.007, 0.008), 0.42, specular=0.3)
    add_grain(button, 30, 0.25, 0.004)
    for i, centre in enumerate(BUTTONS):
        cylinder(f"Button {i}", centre, BUTTON_R, 0.10, 0.25, button, bevel=0.025)

    for name, centre in LEDS.items():
        dome(f"LED {name}", centre, LED_R, led_material(name), 0.05)
    dome("LED power", POWER, POWER_R, led_material("power"), 0.07)

    area_light("Overhead softbox", (-2.5, 7.0, 7.5), (16, 3), 1250, (1.0, 0.98, 0.95))
    area_light("Front fill", (5.0, -3.0, 12.0), (14, 8), 1000, (0.90, 0.94, 1.0))
    world = bpy.data.worlds.new("World")
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.02, 0.02, 0.022, 1)
    bpy.context.scene.world = world

    camera = bpy.data.objects.new("Camera", bpy.data.cameras.new("Camera"))
    camera.data.type = "ORTHO"
    camera.data.ortho_scale = W * U
    camera.location = (0, 0, 10)
    bpy.context.collection.objects.link(camera)
    bpy.context.scene.camera = camera

    light_led("xlr", GREEN, 0.9)
    light_led("power", BLUE, 0.35)


def render(path, width, samples):
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = samples
    scene.cycles.use_denoising = False
    scene.cycles.seed = 31
    scene.render.resolution_x, scene.render.resolution_y = width, round(width * H / W)
    scene.view_settings.view_transform = "Standard"
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGB"
    scene.render.filepath = os.path.abspath(path)
    bpy.ops.render.render(write_still=True)


def cut_overlay(lit_path, centre, path, width):
    """Cuts one lit LED out with a feathered round edge, so it blends into the unlit panel."""
    lit = Image.open(lit_path).convert("RGB")
    k = width / W
    size = 2 * round(OVERLAY_HALF * k)
    left, top = round(centre[0] * k) - size // 2, round(centre[1] * k) - size // 2
    patch = lit.crop((left, top, left + size, top + size))
    alpha = Image.new("L", (size, size))
    c = (size - 1) / 2
    for y in range(size):
        for x in range(size):
            d = math.hypot(x - c, y - c) / (size / 2)
            t = min(1.0, max(0.0, (1.0 - d) / 0.4))
            alpha.putpixel((x, y), round(255 * t * t * (3 - 2 * t)))
    patch.putalpha(alpha)
    patch.save(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("artwork")
    parser.add_argument("output")
    parser.add_argument("--width", type=int, default=2240)
    parser.add_argument("--samples", type=int, default=192)
    args = parser.parse_args()
    os.makedirs(args.output, exist_ok=True)
    out = lambda name: os.path.join(args.output, name)

    build(args.artwork)
    render(out("faceplate.png"), args.width, args.samples)
    bpy.ops.file.pack_all()
    bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(out("faceplate.blend")))

    overlays = ("lock", "hdcd", "phase", "mute")
    for name in overlays:
        light_led(name, GREEN, 0.9)
    render(out("lit.png"), args.width, args.samples)
    for name in overlays:
        cut_overlay(out("lit.png"), LEDS[name], out(f"led_{name}.png"), args.width)
    os.remove(out("lit.png"))


if __name__ == "__main__":
    main()
