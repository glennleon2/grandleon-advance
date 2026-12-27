#ifndef CTA_MENU_SOUND_H
#define CTA_MENU_SOUND_H

/* The sounds of the original's menus (C2:EABA-EB1E and the save at C2:CF37).
   A press of a menu runs between menu_sound_begin and menu_sound_end: the end plays
   the cursor's sound when the press changed something and no other sound answered it. */
void menu_sound_begin(void);
void menu_sound_end(int changed);

/* The cursor moved, or a choice was confirmed or left. */
void menu_sound_select(void);
/* A choice that cannot be made. */
void menu_sound_refused(void);
/* A piece of equipment was exchanged. */
void menu_sound_equipped(void);
/* A shop bought or sold something. */
void menu_sound_traded(void);
/* An item or a tech restored HP, or MP alone. */
void menu_sound_restored(int hp);
/* The game was saved. */
void menu_sound_saved(void);
#endif
