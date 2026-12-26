"""Test screen, world shortcuts and fades."""
WORLD_SCENES = (
    (0x956C, 0x95E0, "create_debug_menu"),
    (0x95E0, 0x96C0, "draw_debug_menu"),
    (0x96C0, 0x976A, "open_debug_menu"),
    (0x976A, 0x9784, "tick_debug_menu"),  # branch table at 9784
    (0x9AB0, 0x9AC6, "blend_debug_menu"),
    (0x9AC6, 0x9C02, "leave_debug_menu"),
    (0x9C58, 0x9C6C, "tick_dialogue_script"),
    (0x9C70, 0x9E44, "world_shortcuts"),
    (0x9EC4, 0x9ED0, "draw_world_actors"),
    (0x9ED8, 0x9F30, "tint_world_palette", 4),
    (0x9F30, 0x9F3E, "world_from_black"),
    (0x9F3E, 0x9F48, "world_to_white"),
    (0x9F48, 0x9F7A, "world_lighten"),
    (0x9F7A, 0x9F88, "tick_fade_actors"),
    (0x9F88, 0x9F96, "tick_fade_actors"),
    (0x9F96, 0x9FC8, "world_darken"),
    (0x9FCC, 0xA010, "create_actor_scene"),
)
