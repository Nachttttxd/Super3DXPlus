"""The attract intro's video (pipeline.py's intro step): the dump's own movie/atruct.bik, or for an Export build with the Gemballa cars
(tools/gemballa.py) the Japan dump's, issue 181. The two are the same 59.5 s at 640x480 with the same subtitles; the Export one has a Z33 where
the Japan one has the Blackbird. A step of its own so that putting the Gemballa cars in or taking them out redoes it (build.py GEM_STEPS)."""
import os


def intro_bik(d, jp):
    """d: the dump's view's data folder; jp: the Japan dump the Gemballa cars come from, or None"""
    if jp:
        p = os.path.join(jp, "data", "movie", "atruct.bik")
        if os.path.isfile(p):
            return p
    return os.path.join(d, "movie", "atruct.bik")
