#!/bin/bash
# Regenerate both Quest launcher images from the 1672 x 941 master.
# Usage: bash tools/make-icon.sh [source.png]
set -eu
art="$(dirname "$0")/../unreal/Art"
logo=${1:-"$art/Crossfade.png"}
ink=0x01010d
if [[ $(ffprobe -v error -select_streams v:0 -show_entries stream=width,height -of csv=p=0 "$logo") != 1672,941 ]]; then
    echo "Expected a 1672 x 941 logo. Check the square icon crop before resizing a new master." >&2
    exit 1
fi

# Keep the spectrum tips inside the banner's safe area.
ffmpeg -v error -y -i "$logo" -vf "
    scale=1184:666:flags=lanczos,pad=1280:720:(ow-iw)/2:(oh-ih)/2:color=$ink,setsar=1,format=rgb24" \
    -frames:v 1 -update 1 "$art/Icon/banner.png"

# Fit the title between full-size halves of the vinyl so it stays legible at
# launcher scale. Exclude the orange bars peeking through the original type.
ffmpeg -v error -y -i "$logo" -filter_complex "
    split=3[top][type][bottom];
    [top]crop=1024:448:320:0[a];
    [type]crop=1672:173:0:451,
        geq=r='if(gt(r(X,Y)-b(X,Y),26),0,r(X,Y))':
            g='if(gt(r(X,Y)-b(X,Y),26),0,g(X,Y))':
            b='if(gt(r(X,Y)-b(X,Y),26),0,b(X,Y))',
        scale=1024:164:flags=lanczos,setsar=1[b];
    [bottom]crop=1024:314:320:627[c];
    [a][b][c]vstack=3,pad=1024:1024:0:(oh-ih)/2:color=$ink,
        scale=512:512:flags=lanczos,setsar=1,format=rgb24" \
    -frames:v 1 -update 1 "$art/Icon/icon.png"
