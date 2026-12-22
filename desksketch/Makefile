# Run with SrvrOS make on the developer disk. Rebuild on every invocation
# so edits made within a single exFAT timestamp tick are picked up.
CONTENTS = Sketch.app/Contents

all:
	$(CC_PREFIX)cc -c -o desksketch.o desksketch.c
	mkdir -p $(CONTENTS)/bin
	mkdir -p $(CONTENTS)/resources
	$(CC_PREFIX)cc -o $(CONTENTS)/bin/sketch desksketch.o
	cp bundle/manifest.json $(CONTENTS)/manifest.json
	cp bundle/welcome.txt $(CONTENTS)/resources/welcome.txt
	srvapp inspect ./Sketch.app

open: all
	srvapp open ./Sketch.app
