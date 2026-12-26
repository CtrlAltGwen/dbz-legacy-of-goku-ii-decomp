"""Map loading. The fourth field tells that r3 must be preserved."""
MAP_LOAD = (
    (0x4174, 0x41D4, "turn_toward_player"),
    (0x441C, 0x4604, "load_play_map", 4),
    (0x4610, 0x46F0, "enter_play_map", 4),
    (0x46F0, 0x47A4, "load_scene_map", 4),
    (0x489C, 0x48FA, "init_scroll_layer"),
    (0x49B0, 0x49B8, "new_scroll_layer"),
    (0x4AC0, 0x4ADC, "init_layer_list"),
    (0x4BC4, 0x4D0A, "flight_view"),
    (0x4D0A, 0x4DAA, "show_map_layers"),
    (0x4DAA, 0x4E42, "load_map_parts"),
    (0x4F42, 0x5040, "init_map_display", 4),
)
