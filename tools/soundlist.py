"""The arcade's sound effects the player uses (tools/pipeline.py prepare_sound copies them to data/sound). Kept apart from the pipeline so that a
change to the list is a quick step of the setup (build.py STEP_ONLY "sound": seconds, not the whole conversion)."""

# race_se: the car's (src/sound.c EFFECT_FILES). crash2, crash3, crash5, crash6, brake1 and brake2 since 1.1.2: the hits and the brakes' squeal as the
# arcade's yt::CSE::Mc_Req plays them (issue 70)
RACE = ("slip wall crash1 crash4 valb1 valb2 valb3 gyap phone2 turbin1 turbin2 turbin3 air1 backfire1 backfire2 hanabi1 hanabi2 rx7_rev1 "
        "crash2 crash3 crash5 crash6 brake1 brake2 other1 other2").split()

# system_se: the menus', the race's callouts and the results'
SYSTEM = ("cursor select cancel gamestart ti_count ti_count2 turning6 finish1 turning turning2 turning3 start321 start_go finish2 cutin2 "
          "tuning_bar result2 result_pass approach2 approach3 turning3_cutin door_open door_close engine_start rybal_intro parts_equip tuning "
          "levelup jack_up jack_down tuning1 tuning2 parts_comp rank win win_bigstar approach5 approach4 approach6 turning5 odo_count turning4 error coin coin_flash parts_get").split()
