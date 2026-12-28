#!/usr/bin/env python3
"""Pictures of the board.

  python3 render_pcb.py           the four kept in the repo, next to nuts.kicad_pcb:
                                  nuts-board-top.png / -bottom.png (3D views) and
                                  nuts-board-in1-gnd.png / -in2-power.png (the inner copper)
  python3 render_pcb.py OUTDIR    flat plots of layer sets for review (top, bottom, in1, in2, all)

Needs kicad-cli, cairosvg and Pillow.
"""
import os
import subprocess
import sys
import tempfile

try:
    import cairosvg
except ImportError:
    cairosvg = None
from PIL import Image, ImageChops

HERE = os.path.dirname(os.path.abspath(__file__))
PCB = os.path.join(HERE, "nuts.kicad_pcb")
WIDTH = 2495          # the 3D views' width once cropped; the layer plots are scaled to match
MARGIN = 12


def _svg(layers, path):
    subprocess.run(["kicad-cli", "pcb", "export", "svg", "--mode-single", "--fit-page-to-board",
                    "--exclude-drawing-sheet", "--drill-shape-opt", "2", "-l", layers, "-o", path, PCB],
                   check=True, capture_output=True)


def _crop(im, box):
    return im.crop((box[0] - MARGIN, box[1] - MARGIN, box[2] + MARGIN, box[3] + MARGIN))


def view_3d(side, out):
    """kicad-cli's 3D render of one side, cropped to the board."""
    tmp = os.path.join(tempfile.mkdtemp(), side + ".png")
    subprocess.run(["kicad-cli", "pcb", "render", "--side", side, "--width", "2600", "--height", "1600",
                    "--quality", "basic", "--zoom", "1.6", "--background", "transparent", "-o", tmp, PCB],
                   check=True, capture_output=True)
    im = Image.open(tmp).convert("RGBA")
    _crop(im, im.getchannel("A").getbbox()).save(out)


def _render_layers_png(layers, out_png, output_width=3600):
    d = tempfile.mkdtemp()
    if cairosvg is not None:
        svg = os.path.join(d, "l.svg")
        _svg(layers, svg)
        cairosvg.svg2png(url=svg, write_to=out_png, output_width=output_width, background_color="white")
    else:
        pdf = os.path.join(d, "l.pdf")
        subprocess.run(["kicad-cli", "pcb", "export", "pdf", "--exclude-refdes" if False else "--drill-shape-opt", "2",
                        "--include-border-title" if False else "--mode-single",
                        "-l", layers, "-o", pdf, PCB], check=True, capture_output=True)
        prefix = os.path.join(d, "p")
        subprocess.run(["pdftoppm", "-png", "-r", "600", "-singlefile", pdf, prefix], check=True, capture_output=True)
        im = Image.open(prefix + ".png").convert("RGB")
        box = ImageChops.difference(im, Image.new("RGB", im.size, "white")).getbbox()
        if box:
            pad = 20
            im = im.crop((max(0, box[0] - pad), max(0, box[1] - pad),
                          min(im.width, box[2] + pad), min(im.height, box[3] + pad)))
        im.save(out_png)


def inner_layer(layer, out):
    """One inner copper layer with the outline, holes cut out, on white, cropped to the board
    and scaled to the 3D views' width."""
    d = tempfile.mkdtemp()
    raw = os.path.join(d, "l.png")
    _render_layers_png(f"Edge.Cuts,{layer}", raw, output_width=3600)
    im = Image.open(raw).convert("RGB")
    box = ImageChops.difference(im, Image.new("RGB", im.size, "white")).getbbox()
    im = im.crop(box)
    w = WIDTH - 2 * MARGIN
    im = im.resize((w, round(im.height * w / im.width)), Image.LANCZOS)
    page = Image.new("RGB", (WIDTH, im.height + 2 * MARGIN), "white")
    page.paste(im, (MARGIN, MARGIN))
    page.save(out)


def repo_images():
    for side in ("top", "bottom"):
        view_3d(side, os.path.join(HERE, f"nuts-board-{side}.png"))
    inner_layer("In1.Cu", os.path.join(HERE, "nuts-board-in1-gnd.png"))
    inner_layer("In2.Cu", os.path.join(HERE, "nuts-board-in2-power.png"))
    print("wrote nuts-board-top.png, -bottom.png, -in1-gnd.png, -in2-power.png")


def review(out):
    os.makedirs(out, exist_ok=True)
    sets = {
        "top": "Edge.Cuts,F.Cu,F.Silkscreen,F.Courtyard,User.Drawings",
        "bottom": "Edge.Cuts,B.Cu,F.Courtyard",
        "in1": "Edge.Cuts,In1.Cu",
        "in2": "Edge.Cuts,In2.Cu",
        "all": "Edge.Cuts,F.Cu,B.Cu,F.Courtyard",
    }
    for name, layers in sets.items():
        _render_layers_png(layers, os.path.join(out, name + ".png"), output_width=2400)
    print("rendered", ", ".join(sets))


if __name__ == "__main__":
    review(sys.argv[1]) if len(sys.argv) > 1 else repo_images()
