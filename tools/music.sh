#!/bin/sh
# the game's credits track (Credits.cs plays psyPawlowaAudio3 once) into romfs/snd. Run from port/.
set -e
mkdir -p ../build
cc -O2 tools/music.c -lm -o ../build/music
ffmpeg -v error -i ../ExportedProject/Assets/Resources/music/psyPawlowaAudio3.ogg -ac 2 -ar 22050 -f s16le - | ../build/music romfs/snd/credits

# the tunnels and the disconnect endings, from the game's own sounds and timings
S=../ExportedProject/Assets/Resources/sounds/source
make_track() { out=$1; shift; ffmpeg -v error "$@" -ac 2 -ar 22050 -f s16le - | ../build/music romfs/snd/$out; }
make_track tunnelin -i $S/R_Tunnel_4.ogg -i $S/MorphStart.ogg -filter_complex \
  '[1]adelay=6000:all=1[b];[0][b]amix=inputs=2:duration=longest:normalize=0,atrim=0:8'
# the startup splash (tools/intro.py): shards, the bullet, then the two words as they land
make_track splash -i $S/MorphStart.ogg -i "$S/bullet bziu.wav" -i $S/super.wav -i $S/hot.wav -filter_complex \
  '[0]adelay=100:all=1[a];[1]adelay=350:all=1,volume=0.5[b];[2]adelay=1400:all=1[c];[3]adelay=1800:all=1[d];[a][b][c][d]amix=inputs=4:normalize=0,volume=1.5,alimiter=limit=0.95,apad,atrim=0:3.8'
# piOS coming up (APPbootscreen.cs): the launch, then the logo
make_track boot -i $S/piOSLaunch.ogg -i $S/piOSShowLogo.ogg -filter_complex '[1]adelay=2000:all=1[b];[0][b]amix=inputs=2:duration=longest:normalize=0'
make_track tunnelshort -i $S/R_Tunnel_4S.ogg -af 'atrim=0:2,afade=t=out:st=1.4:d=0.6'
make_track tunnelout -i $S/R_Tunnel_6.ogg -af 'atrim=0:4.5,afade=t=out:st=3:d=1.5'
# subway and alley: the hum swells, two glitches around the red box, then the disconnect
for n in 4 1; do
make_track bye$n -stream_loop -1 -i $S/DisconnectLooping.ogg -i $S/R_Glitch_0.wav -i $S/R_Glitch_0.wav -i $S/R_Disconnecting_$n.ogg \
  -filter_complex "[0]atrim=0:18,volume='0.5*if(lt(t,5),t/5,if(lt(t,7.2),1,if(lt(t,8.2),8.2-t,if(lt(t,12.5),0,if(lt(t,13),(t-12.5)*2,if(lt(t,14.5),1,max(0,(17.5-t)/3)))))))':eval=frame[h];[1]adelay=7000:all=1[a];[2]adelay=12400:all=1[b];[3]adelay=14500:all=1,volume=0.5[c];[h][a][b][c]amix=inputs=4:duration=longest:normalize=0,atrim=0:23.5"
done
# Hall of Fame: the hum under the whole fight, looped
make_track hum -i $S/DisconnectLooping.ogg -af 'volume=0.35'
make_track bye2 -i $S/R_Disconnecting_2.ogg -af 'volume=0.5,adelay=700:all=1,atrim=0:7'
# 99DOG1 and 22HACKER: the glitch when you move out of turn, the disconnect hum, the security camera
make_track glitch -i $S/R_Glitch_0.wav -af 'atrim=0:1'
make_track camera -i $S/R_Camera_Weird.ogg -af 'atrim=0:20'
