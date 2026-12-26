# Build an ALFP ROM from src/, data/ and assets/.
ENGINE = map_objects scenery actor_manager map_screen bursts shots services map_layers enemy_actions behaviors actor_paths sound menu_screens system_screens menus full_screens saves map_load world_scenes destructors methods draw_order format camera runtime_support descriptor_actions question button_drawing unused_variants rectangles shared_tiles

.PHONY: compile clean
compile:
	python3 -B tools/image.py

clean:
	rm -rf build
