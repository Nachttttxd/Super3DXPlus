"""data/coin.wpk: the Maxi Coin that drops onto the car after a won ghost battle (the arcade's data/menu3d/mxicoin.igb, clMenuCoin), for src/ghostmenu.h;
and beside it data/tgfloor.wpk: the floor grid under the ghost battle's two cars as they come in (data/menu3d/demo/Target_anm.igb's GRID_ROOT, its
lines fading out from the middle by grid.tga's alpha; clRaceThread::TgMatchingInformationYield draws the whole model, cars' nodes and all).

usage: pack_coin.py <arcade root> <out.wpk>"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pack  # noqa: E402


def main():
    root, out = sys.argv[1:3]
    places = [(f"{root}/data/menu3d/mxicoin.igb", lambda m: [(m["matrix"], 0)])]
    pack.scene.NORMALS_1_1 = True  # (its normals are in the old vertex format's block 1, as the GET screens' wheels')
    textures, order, meshes, _ = pack.collect([], None, (1024,) * 3, places, None, lit=True, opaque=lambda m: True)
    short = {n: n.replace("\\", "/").rsplit("/", 1)[-1] for n in order}
    textures = {short.get(n, n): t for n, t in textures.items()}
    order = [short[n] for n in order]
    meshes = [(g, short.get(n, n), fl, v, t, mat and (mat[0], short.get(mat[1], mat[1]), short.get(mat[2], mat[2]), mat[3])) for g, n, fl, v, t, mat in meshes]
    pack.write(out, textures, order, pack.split_by_chunk(meshes, 0), 0, lit=True)
    print("  %s: %d meshes, %d textures" % (os.path.basename(out), len(meshes), len(order)))
    floor(root, os.path.join(os.path.dirname(os.path.abspath(out)), "tgfloor.wpk"))


def floor(root, out):
    places = [(f"{root}/data/menu3d/demo/Target_anm.igb", lambda m: [(m["matrix"], 0)])]
    textures, order, meshes, _ = pack.collect([], None, (1024,) * 3, places, None, keep=lambda m: m["name"] == "gridShape")
    pack.write(out, textures, order, pack.split_by_chunk(meshes, 0), 0)
    print("  %s: %d meshes, %d textures" % (os.path.basename(out), len(meshes), len(order)))


if __name__ == "__main__":
    main()
