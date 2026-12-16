"""Maximum Tune 3's and 3DX's entry and select music, which 3DX+ leaves unused beside its own (VOLUME > MUSIC, issue 94). Kept apart from the
pipeline's list, so that a build from before gets them by a quick step (build.py STEP_ONLY "menu-music"), not the whole conversion."""

TRACKS = "maxi3/sys_01 maxi3/sys_02 maxi3dx/wm3DX_sys_01_ent maxi3dx/wm3DX_sys_02_sel".split()
