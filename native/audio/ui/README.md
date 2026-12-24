# The menus' sounds

Three sets of short sounds, copied unchanged from LibreCorsa's `public/audio/ui/` (commit `0c8c1a1db`), the Ogg Opus
files only:

- `felt/`: a real upright piano played softly, in a small studio room
- `desk/`: real hand actions: a fingertip on wood, a trackpad's click, switches, a key, a page, a drawer
- `marimba/`: a real marimba played softly with soft mallets

`manifest.json` lists each cue's takes with the design and request each was made from.

## Source and licence

LibreCorsa rendered them with [Earshot](https://github.com/Leonxlnx/earshot) 1.0 (MIT). Its designs are learned from CC0
and public-domain recordings, and what it renders is free for any use, no credit required. LibreCorsa's
`scripts/audio/earshot_ui_sounds.py` makes them again.
