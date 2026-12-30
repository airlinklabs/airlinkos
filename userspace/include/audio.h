/* Airlink OS - audio control through the kernel ALSA interface (no external libraries) */
#ifndef AUDIO_H
#define AUDIO_H

extern int audio_has_card;
extern int audio_has_ctl;
extern int audio_muted;
extern char audio_card_name[80];
extern char audio_ctl_name[40];

int audio_init(void);              /* scan /dev/snd/controlC*, returns 0 if a playback control was found */
int audio_volume_get(void);        /* 0..100, -1 if unavailable */
int audio_volume_set(int pct);     /* 0..100 */
int audio_mute_set(int muted);
int audio_play_chime(void);        /* play a short test sound on /dev/snd/pcmC*D0p, 0 on success */

#endif
