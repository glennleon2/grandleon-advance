# Player movement source check

Direct REA inspection of the unchanged USA SNES image establishes the following
manual field-movement behavior. Evidence is retained in ignored
`build/re/rea-player-diagonal-correction-mcp.json`.

- C0:88EE indexes the sixteen-entry direction table at C0:8902. Nibbles
  containing either opposing direction pair dispatch the no-op at C0:8924.
- The four cardinal arms and four diagonal arms C0:8925..8A6C publish signed
  `$10` walk or `$20` run increments, in 12.4 coordinates. Every valid
  diagonal publishes the same increment on both axes every tick. There is
  no `1/sqrt(2)` normalization or alternating zero-step diagonal frame.
- C0:8E21,8EF1,8FC1,909C test the diagonal's complete forward corner against
  people. A solid contact cancels both components. The three terrain feelers
  then select the complete diagonal, a cardinal fallback, or no movement.
  The outer corner cannot be cut when both other feelers are clear.
- C0:A0C9..A170 keeps the existing facing if it matches either axis of the
  requested diagonal. Otherwise it selects the horizontal direction.
  Cardinal arms set their facing directly.

The previous GBA helper used `181/256` normalization, producing idle ticks
during continuous diagonal walking and alternating one/two-pixel running
steps. Those zero-step ticks selected an idle pose in the renderer, explaining
the reported stutter. The phase approximation is removed. The old halfword
remains zero in `GameState` to preserve the established debugger layout.

The field host now checks complete one- or two-pixel source vectors rather
than resolving a diagonal as separate X and Y moves. Terrain feelers retain
the actor's original fractional foot left by a script, as person feelers
already did. Existing source cardinal corner-nudge fallback is preserved.

Regression fixtures check each frame of all four diagonals at walk/run speed,
all prior facing directions, wall sliding, a blocked outer corner, diagonal
person contact, and preservation of the actor's fractional coordinates.

The manual animation selector also follows C0:A171,A18C,A211: held walk uses
animation 1 even when blocked; a running step uses 6 when displacement survives,
otherwise the lead's head-shake pose is **hexadecimal 0x17 (23 decimal)**. Release
or an invalid opposing-key nibble selects idle 0. A selector change resets the
frame/tick, and repeated held input keeps advancing the same animation. This
selector runs only when manual movement is processed; subsequent event
instructions can reclaim the animation. Static REA evidence is retained as
`build/re/rea-player-blocked-animation-mcp.json`,
`ev_3d1b10ad2562d7713c1cf8c9f6b3c46893f9c705dcca5ba6967d0b08225fb181`.

Evidence IDs:

- `ev_110eda4e1345cf8ecd677e859bf8513721c1aebbf469b1a7cc60d5f8a33f72d9`
- `ev_10648aa3cdaba799b26e5b81a2adc04a2398ad9dd9467c5d967ec4f0380624af`
- `ev_5e293b3caf01ac95ffe95c1871bbf751d9e41c24b220dc51a438d7f6d424239a`
- `ev_d3afbde418a0712b87a3e9ee605b0c4430b6678540f4d88d18eb3e6d777f69bd`

The ROM SHA-256 is
`06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9`.
These are static observations of the source executable; the regression
fixtures execute the GBA implementation independently of the SNES oracle.
