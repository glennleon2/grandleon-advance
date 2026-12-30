# Reported presentation issues

The current cartridge uses the shared scene, renderer and audio paths. The detailed
causes and evidence for the earlier corrections are in
[presentation-regressions.md](presentation-regressions.md). A source-correct
finding is retained here so it is not lost or changed into a port divergence.

| Report | State | Correction or finding |
| --- | --- | --- |
| Lavos Shell / 1999 red veins disappear into green | Corrected | Source flesh palette ramp is preserved separately during reduction; both mouth poses use it. |
| Lavos upper spikes move with the sky | Corrected | The misty spikes are painted in the sky, which now keeps to the shell's scroll; the mist drifts before them in a strip of its own. |
| Lavos Shell's checkered shadow | Corrected | The shadow is the rippling water itself, darker, from the body's lower edge to an even curve before it. |
| Green band under Lavos Shell | Corrected | The stage's own filling between the feet is left out; the shadow lies there. |
| Hard-edged cloud before Lavos Shell | Corrected | The drifting mist is soft light added to the sky. |
| Lavos Shell's top edge tears | Corrected | Every row blended with the sky keeps to the shell's scroll. |
| Enemies beside Lavos Shell are lost against it | Corrected | They stand further out over open water, a little smaller, each with a shadow; the shell behind them is hazed. |
| Victory pose between Lavos Shell's forms | Corrected | A fight whose flags have bit 0 ends without it (C1:35A9). |
| Lavos Shell's top edge changes colour abruptly | Corrected | Five rows of mixed colours lead from the sky's picture of the shell to the shell itself. |
| Dots in the shell fight's sky | Corrected | The storm, mist and shadow are drawn without dithering. |
| Walking back to Lavos Shell between forms | Changed (DIV-051) | The original asks for it. The next form now starts after a two-second pause, in which Start still opens the menu. |
| Start menu opens through torn lines on a boss stage | Corrected | The screen goes dark before the menu's page replaces the stage's scanline tables. |
| Marle jumps and victory poses pan the battle camera | Corrected | Framing uses the entry pose at the actor's current feet; results retain the battle view. |
| L/R-swapped dialogue closes again at its old edge | Corrected | The chosen edge survives all four renderer closing frames. |
| Kitchen beef jerky / capsule reward loses BGM | Corrected | The saved song resumes when the fanfare ends, including while subsequent messages remain open. |
| Other scenes with several reward banners | Corrected | The saved-song handoff is shared; it does not depend on room or item IDs. |
| Arena of the Ages Yes/No modal | Corrected | Binary choices use the existing single-line, two-column answer layout. |
| Dorino sleeping tune crackles or pops near its tail | Corrected | Quiet output retains fractional error and voice gain retains precision between factors. Source samples are unchanged. |
| Other inns and similarly quiet music tails | Corrected | Both audio changes apply in the shared mixer. |
| Inn camera centers then goes back up after rest / at exit | Corrected | Scripted camera handoff retains its crop. Dorino rest and departure plus Truce and Porre bounds are covered. |
| Accessory statistics and unexpected red values | Corrected | Cached equipment lists refresh the same status calculation used by the Status page. |
| Marle: Magic Scarf to Sight Scope shows extra red stats | Corrected | The prepared comparison changes Magic 22 to 20; other displayed stats are unchanged. |
| Dorino elder talks to Toma immediately on entry | Source behavior | Scene 137's startup function begins this one-time conversation. A full world-host first-entry fixture opens it; the repeat-entry fixture with the source completion flag does not. |
| Wind Scene synth becomes harsh at low levels | Corrected precision | Shared voice-gain rounding was corrected. Source samples, instruments and tuning are retained; no replacement soundfont was introduced. |
| Ice looks purple in Denadoro | Source colors | The original crystal palette is blue-violet. Its source palette words and tiles are unchanged. |
| Crono's eyes / hair disappear after Ice, including victory | Corrected | The retained source battle OAM priority is selected before OBJ overlap masks and kept through victory. |
| Fire fails to burn some Ogan hammers | Corrected | Formation scans include the original twelve eligible objects, including hidden replacement forms, rather than stopping at six. |
| Flamethrower fails to burn Ogan hammers | Corrected | The same formation correction applies. Source Ogan AI reacts to the Fire element; both Fire and Flamethrower carry it. |
| Human Gran / Leon use creature portraits | Corrected | Sprite 53 uses the boy portrait before the reveal. Creature sprites use their own faces; post-fusion messages 23-26 retain the revealed faces even when the source returns to sprite 53. |
| Gran / Leon transformation animation and colors | Checked | The full native scene runs the original selectors and palette rotations through both battles and the post-fusion exchange. The remaining post-fusion portrait override is covered by cartridge units. |
| Medina wardrobe sides and Gate swirl clipping / alignment | Corrected | The source BG window masks the wardrobe; both Gate OBJ pieces remain intact. The imageless room object's upload restores the last three shared palette colors. |
| Other Gates look damaged | Corrected | Nine Gate scenes were checked through opening and closing; the shared window and palette corrections apply to them. |
| Ayla clipped during the Reptite introduction | Corrected | The Mystic Mountains crop shifts down to keep the rescuer's feet inside the handheld view; the source path and camera are retained. |
| Forest Maze Select exit is too short / stray cells | Corrected | All four north-passage cells are marked; the unreachable row above is hidden. |
| Moving pixels in Forest Maze's left shadows | Source behavior | The original tile and palette animation matches the 24-frame native comparison. |
| Ioka feast dance buttons and X/Y prompt | Corrected | Prompt and five dances use L/R/Select/Start/A; B stops dancing. Select/Start become ordinary menu controls after the scripted dance function ends. |
| Fair dance might have the same problem | Checked separately | Its original A/B/L/R mapping and B dance/run distinction are retained and covered by the ARM activity check. |
| Grandleon repair tints dialogue windows | Corrected | Dialogue and portrait palettes retain ordinary screen brightness when source BG3 is excluded from fixed-color math. |
| Cyrus memories and Frog King brightness / flashes | Corrected math | The same color-math correction applies. Original F0/F1 clocks, programmed flashes and full-screen fades remain. |
| First Knights message has the wrong portrait | Corrected | The plural Knights line uses the same soldier portrait as the following singular line. |
| Magus cropped in Cyrus's death scene | Corrected | Source-view crop includes the visible principals; the held y=110 crop becomes y=84. |
| Young Glenn and Cyrus use adult portraits in the next memory | Corrected | Scene 119 uses the boy and Fritz portraits belonging to the source NPC sprites. |
| Cyrus clipped in the bridge memory | Corrected | The visible-body crop moves y=96 to y=76 without changing the source event. |
| Sealed chests allow input before their music finishes | Checked | The source EE sound wait remains outside automatic reward BGM handoff. Repeated A presses remain held through song 2E. |
| Fiendlord's Keep missing on Select world map | Corrected | Select includes live scenery OBJ pieces as well as backgrounds; Vynega's Fort shares this fix. Party and wildlife sprites are excluded. |
| Pendulum sound end crackle regression | Unchanged | The earlier pendulum end-of-sound and echo-tail handling was not changed by the shared gain correction. |
| Fiendlord's Keep reveal pauses / reverses during the pan | Corrected | Locked, stationary-party E6 reveals keep their entering crop through the authored scroll, pauses and reversals. The rule applies across rooms, with combat and moving-party exclusions. |
| Enable 3D Bosses setting | Implemented | On by default, including old saves. Off restores regular Magus, Dream Devourer and all three Lavos rooms; Magus has no curtain. A or Left/Right toggles it. |
| Ice Sword II's iceberg is not cut into sliding slices | Corrected | BG3 line motion now reaches every 3D boss stage, for all techs that use it, and a split that is told to hold no longer closes again. |
| Ice iceberg disappears during the real Flea fight | Cache faults corrected; reproduction open | Real Flea, after the decoy, passes eleven Ice casts interleaved with other techs. Shared effect storage is now invalidated before title/Extras reuse, and converted map cache ownership includes palette bank and stage context. The reported missing iceberg has not been reproduced. |
| Magic Cave Frog fragment throughout battle | Open investigation | Fresh idle and selected poses were compared with the original assembly and source OAM/VRAM. The raised piece is present in original ready poses too; a distinct stale piece through subsequent poses/defeat has not yet been isolated. This is not treated as a defeat-only issue. |
| Ioka A dances / B stops; menus after event | Corrected | The remap applies only while Crono's dance function is active. Other rooms retain their controls. |
| Inner Lavos flashes before its reveal | Corrected | Direct reloads retain the dark entry required by scene 474's DF transition at body062C, allowing scene 475's F0/FF to perform the only reveal. The normal doorway route is covered separately. |
| Ayla and Kino 32x32 eye colors | Corrected | Eye-only native palette overrides use blue-gray shades biased toward blue. Indexed pixels, pupil speckles and other palette entries are preserved. |
| Keep entrance hall Select blocks beside middle stairs | Corrected | The disconnected three-cell statue shelves at columns 8/14, rows 13-15 are hidden from Select. All seven scene copies sharing that geometry use the correction; gameplay collision is unchanged. |
| Settings submenu scrollbar | Implemented | The existing list scrollbar follows the twelve visible rows and the thirteenth setting. |
| Gate small sphere vanishes before expansion | Source ordering | The small marker's activation function explicitly hides it (for example scene 227 object 11, body061A) as the opening sequence takes over. |
| Battle camera moves away then back between hits/turns | Corrected | An oversized formation keeps its action view for up to 48 idle frames. A new action immediately computes its own view. ARM cases cover the idle gap and an immediately different actor; the bottom Cursed Woods encounter is compared before/after. |

## Current verification

The boss setting was exercised from saved On and Off states through all five
battles, and through the actual Settings controls. Its original default rows keep
their layout; selecting the thirteenth option scrolls it into the existing list.
The ARM stage-ownership test covers all five rooms and confirms Ocean Palace
Lavos remains a regular room in both modes.

The stationary-party pan rule is covered in the ARM camera-handoff test, including
multiple room IDs, the complete castle source-y range, a moving lead and a visible
enemy. The castle trace retains crop 14 while moving from y=414 to y=62, with no
backward step. Source E6 commands and waits are unchanged.
