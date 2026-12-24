# BattleTech CHI C recreation — build.
CC      = cc
CFLAGS  = -std=c99 -Wall -Wextra -O2 $(shell sdl2-config --cflags)
LDFLAGS = $(shell sdl2-config --libs)
SRC     = src/main.c src/loop.c src/render.c src/map_window.c src/platform.c src/assets.c src/blit.c src/combat.c src/battle.c src/spawner.c src/font.c src/scene.c src/bld.c src/world.c src/savegame.c src/saveload.c src/training.c src/anm.c src/startup.c src/audio.c src/world_panel.c src/world_overlay.c src/world_anim.c src/mission.c src/story.c
OBJDIR  = build
BIN     = $(OBJDIR)/btech-c

all: $(BIN)

$(BIN): $(SRC)
	@mkdir -p $(OBJDIR)
	$(CC) $(CFLAGS) -o $@ $(SRC) $(LDFLAGS)

run: $(BIN)
	./$(BIN)

selftest: $(BIN)
	./$(BIN) --selftest

fixture:
	python3 ../tools/verify_fixture.py

clean:
	rm -rf $(OBJDIR)

.PHONY: all run selftest fixture clean
