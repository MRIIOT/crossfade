#!/bin/bash
# Makes the app's wide banner and its square icon from a picture of the game and the logo.
# Usage: tools/make-icon.sh picture.png   (1920x1080, filmed with -JiggaPoster)
set -e
cd "$(dirname "$0")/../unreal"
logo=Content/MenuArt/JiggaLogo.png
# A soft shadow keeps the logo clear of the sky.
ffmpeg -v error -y -i "$1" -i $logo -filter_complex "
[1]format=rgba,crop=2172:480:0:130,scale=1230:-1,split[l][k];
[k]colorchannelmixer=rr=0:gg=0:bb=0:aa=.85,pad=iw+160:ih+160:80:80:color=black@0,gblur=22[s];
[0]crop=1600:900:320:150,scale=1920:1080,eq=saturation=1.08[b];
[b][s]overlay=(W-w)/2:30-70:format=auto[t];[t][l]overlay=(W-w)/2:42:format=auto,scale=1280:720:flags=lanczos" -frames:v 1 -update 1 Art/Icon/banner.png
ffmpeg -v error -y -i "$1" -i $logo -filter_complex "
[1]format=rgba,crop=2172:480:0:130,scale=850:-1,split[l][k];
[k]colorchannelmixer=rr=0:gg=0:bb=0:aa=.85,pad=iw+160:ih+160:80:80:color=black@0,gblur=20[s];
[0]crop=900:900:742:150,eq=saturation=1.08[b];
[b][s]overlay=(W-w)/2:30-70:format=auto[t];[t][l]overlay=(W-w)/2:46:format=auto,scale=512:512:flags=lanczos" -frames:v 1 -update 1 Art/Icon/icon.png
