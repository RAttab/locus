/* sound.h
   Remi Attab (remi.attab@gmail.com), 19 Nov 2023
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

// -----------------------------------------------------------------------------
// sound
// -----------------------------------------------------------------------------

enum render_sound : unsigned
{
    sound_nil = 0,

    sfx_button,

    sound_len,
};

float sound_mix_master(void);
void sound_mix_master_set(float);
float sound_mix_sfx(void);
void sound_mix_sfx_set(float);

void sound_sfx_play(enum render_sound);
