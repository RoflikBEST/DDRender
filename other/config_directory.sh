#!/bin/sh
case "$(uname -s)" in
CYGWIN* | MINGW* | MSYS*)
	explorer "$APPDATA/DDRender/"
	;;
Darwin*)
	open "$HOME/Library/Application Support/DDRender/"
	;;
*)
	xdg-open "${XDG_DATA_HOME:-$HOME/.local/share}/ddrender/"
	;;
esac
