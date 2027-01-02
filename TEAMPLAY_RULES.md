# Team Play Mode — Rules (draft v0.6)

A team mode where **all teammates are active at the same time**. Teams have 1 to 3 duelists
(2v2, 3v3, 3v2, ...). The rules engine still sees two players (team 0 and team 1); each team's
**duelists** have private zones that are live at once. ("Option B" — see Architecture below.)

## Practice (no opponents)

- Host a Team Play room with **0** duelists on the second team (1, 2 or 3 against nobody).
- There is no rock-paper-scissors: everyone on the team is asked "go first or second?", and the
  first answer counts.
- The empty side's turns pass on their own (straight to the End Phase), and it never chains.
  Anything else it would have to decide is asked of your team instead.
- The empty side cannot lose: its LP can go below 0 and it can "draw" from its empty Deck, and
  the duel carries on. Your team still loses normally.
- Undo needs no approval: there is nobody to ask, so it is accepted at once.

## Zones

| Zone | Shared by the team? |
|---|---|
| Field (Monster / Spell & Trap / Field / Extra Monster Zones) | Shared — same size as a normal duel |
| Graveyard | Shared |
| Banished | Shared |
| Life Points | Shared |
| Hand | **Private** (per duelist) |
| Main Deck | **Private** (per duelist) |
| Extra Deck | **Private** (per duelist) |

## Setup and turn structure

- **Opening hand:** each duelist draws 5.
- **Turn 1:** every duelist on the team going first skips their draw.
- **Draw Phase:** every duelist on the turn team draws 1.
- **Normal Summon / Set:** once per **team** per turn, unless an effect grants more.
- **Hand size limit:** per duelist. In the End Phase, only cards from a hand that is over the
  limit can be discarded, but **either teammate** may make the choice. E.g. duelist 1 holds 8
  and duelist 2 holds 6: either player picks the discard, and only duelist 1's cards are valid.
- **Who acts:** either teammate, whoever responds first. This covers your own turn's open
  game state, chain responses on either turn, and every prompt from an effect, including
  choices for an effect activated from your teammate's hand.
- **Simultaneous answers:** the first answer the server receives is used. The other teammate's
  prompt closes.
- **Time limit:** one clock per **team**. It keeps running through an undo: taking back an action gives no
  time back, and with **Undo: ask opponents** it also runs while the opponents decide.

## Extra Deck

- Either teammate can Special Summon from **either** Extra Deck (summon procedures and
  effects of cards in shared zones are team-wide).
- An effect activated from a duelist's hand still reaches only that duelist's Extra Deck
  (rule 1 below).
- Face-up Pendulum Monsters sent to the Extra Deck go to their **owner duelist's** Extra Deck.

## Effect scope (team-play rule)

Team play does not change any card's text. It adds a rule for **which hands, Decks and
Extra Decks an effect can reach**. That depends on **where the effect is activated**:

- **The card goes onto the field to activate** → team-wide (rule 2). This covers Spells and
  Traps played from the hand, Field Spells, and Pendulum Scales.
- **The effect activates while the card is still in the hand** → bound to that duelist
  (rule 1). This holds even if the card leaves the hand as a cost (e.g. a hand trap that
  discards itself).

### 1. Effects activated from a private zone (hand, Deck, Extra Deck)
The effect is **bound to the duelist who holds the card**.
- It can see and affect only **that duelist's** hand, Deck and Extra Deck, plus the
  shared zones (field, GY, banished).
- It cannot see or affect the teammate's hand, Deck or Extra Deck.
- "Your hand" / "your Deck" means that duelist's. No choice is needed on your own side.

### 2. Effects of cards in a shared zone (field, GY, banished)
The effect has **team-wide access**.
- **Seeing, counting and selecting** cover all teammates' hands, Decks and Extra Decks
  together. E.g. "+100 ATK for each card in your hand" counts both hands, and
  "discard 1 card" can discard from either hand.
- When the effect **draws, mills, excavates or uses the top of a Deck**, **choose a duelist** to
  apply it to. E.g. "draw 1", "send the top 3 cards of your Deck to the GY", "excavate the top 3 cards".
- Cards that **go back** to a hand, Deck or Extra Deck need no choice: each goes to its owner (see
  "Returning to the owner").
- **Once a duelist is chosen for a team, the whole effect applies to that duelist only** for
  that team: their hand, Deck and Extra Deck. E.g. Graceful Charity: the chosen duelist draws 3
  and discards 2 from their own hand. Card Destruction: one chosen duelist on each team discards
  their hand and draws.
- Effects with no choice keep team-wide access (e.g. a searcher lists both Decks).

### 3. Effects on the opposing team
Whenever an effect will affect the **opponent's** hand, Deck or Extra Deck, the activating
player **chooses one opposing duelist** to apply it to.
E.g. "your opponent discards 1", "look at your opponent's hand", "your opponent draws 1".

### When the choice is made
A duelist is chosen **when the effect is activated** and shown to everyone, so players know
who is affected before they respond. If a cost already needs it (e.g. Card Trooper milling as
a cost), the choice is made then and used for the whole effect. Exception: an effect that does
not declare what it will do (no operation info, e.g. Pot of Duality) is asked the first time it
reaches a Deck or hand, which can be while it resolves. Choosing a duelist is a team-play procedure, **not
targeting**. It does not interact with "cannot be targeted" or "change the target player".

### Triggered by one duelist's cards
When an effect is triggered by cards in **one duelist's** hand, Deck or Extra Deck (e.g. "if your
opponent adds a card from their Deck to their hand"), that duelist is the choice for their team.
Nobody is asked, and the choice is announced. What counts is who had the cards when it happened,
even if they have been discarded or played since.

If several teammates did it one after the other, the effect can be used once for each: the options
read "Respond to [name]", in the order it happened. If it happened to all of them at once, the
whole team is affected.

### Lingering effects ("for the rest of this turn…")
Restrictions and other lasting effects an effect creates (e.g. "neither player can add cards from
the Deck to the hand") apply per team to the duelist that effect applies to:
- the effect is bound to one duelist (rule 1, or a chosen duelist) → only that duelist is affected;
- otherwise → the whole team.

Restrictions a card puts on its own user follow the next section instead.

E.g. **Droll & Lock Bird** (activated from the hand) locks only the duelist who added the card
and the duelist who activated Droll. Their teammates can still add from the Deck and draw.
The cards of whoever is locked show a padlock; point at one to see which card did it.

Those lasting effects keep that binding whenever they act later, even outside a chain and after
the card has left the hand. E.g. **Mulcharmy Fuwalos**: every "draw 1 each time…" draw comes from
the activating duelist's Deck, and its End Phase check counts and shuffles only that duelist's hand.

### Restrictions on yourself ("locks")
"You cannot Special Summon this turn, except DARK monsters", "you cannot Special Summon the turn you
activate this" and similar lock **one duelist**, not the team:
- **Who is locked:** the duelist who used the card, plus any teammate who paid for it with a card from
  their own hand, Deck or Extra Deck. A card in a hand, Deck or Extra Deck is used by its holder. A
  card on the field, in the GY or banished is used by whoever clicked it.
- **Their cards are locked too:** hand, Extra Deck and every monster that belongs to them, including
  monsters already on the field. A teammate may use those monsters for a summon the restriction
  allows. E.g. A is locked to DARK: B can use A's monsters to summon a DARK Link Monster.
- **The new monster belongs to whoever summoned it.** B's Link Monster is free of A's lock, unless B is
  locked or the monster comes with its own restriction.
- If a locked duelist clicks a shared card their lock forbids, a Spell/Trap counts as used by a teammate
  who is not locked (that is how setting a card passes it on). A monster summoned from a teammate's
  Extra Deck then counts as summoned by that teammate.
- "The turn you activate this" looks only at what that duelist summoned this turn.
- A monster that leaves the field or changes sides goes back to belonging to its owner.
- **Shown** with a padlock on the locked cards; hover one to read the restrictions.
- **Still per team:** Normal Summons, "once per turn", and limits that count uses ("you can only
  activate 1 other Mulcharmy monster effect this turn"). Battle restrictions too,
  because the phase is shared: "you cannot conduct your Battle Phase", "your monsters cannot attack",
  "cannot attack directly" (*S:P Little Knight*). "If you did not attack this turn" looks at the whole team.
- Not covered yet: a monster's own special way of summoning that tributes or banishes a locked monster
  without calling it Fusion, Ritual, Synchro, Xyz or Link material is not checked against the lock.

Engine: `effect::team_lock`, `field::team_user`, `field::team_material_allowed`; the server names the
clicking duelist with `OCG_DuelSetTeamActor`, clients get `MSG_TEAM_LOCK`. Test: `teamplay_lock_test`.

### Returning to the owner
"Return to its owner's hand/Deck/Extra Deck" sends the card back to the duelist whose Deck it
started in. No duelist is chosen.

The same goes for every card of your team that enters a hand, Deck or Extra Deck from the field, GY or
banished ("add 1 card from your GY to your hand", "shuffle into your Deck"), even when a duelist is chosen
for another part of the effect: with "shuffle 5 cards into the Deck, then draw 2" each card goes to its
owner's Deck, and the chosen duelist draws. If returned cards are placed "in any order" and belong to
several Decks, each Deck is put in order separately. Only a card taken from another team, which has no
owner on yours, asks which duelist gets it.

With three or four teams, cards returned to "your opponent's" hand or Deck go back to the team that owns them.
Only when you give an opponent a card that is not theirs (*Parasite Paracide*) do you choose which one.

### Continuous effects
Effects that are never activated (e.g. a field card whose ATK = cards in your hand) follow
where the card is. On the field, GY or banished: team-wide (rule 2).

## Viewing

- You can always see your teammates' hands.
- The client has a hand-view toggle: **my hand**, each **teammate's hand** in turn, then
  **all hands**.
- Each side shows **one Deck pile and one Extra Deck pile**, with every duelist's card count on it in
  player order ("15 / 12 / 15"). Your own side shows your own pile.
- Clicking a pile **lists that team's players**; pick one to open their Extra Deck. A star marks a
  player whose pile has a card that can be used right now. The Deck works the same way, but only
  lists players who can use a card in it (in replays, everyone's Deck can be looked through).
- Cards are outlined **red** for duelist 1, **blue** for duelist 2 and **green** for duelist 3.
- The duel log puts the **team and player name** before each action, so everyone can see
  which teammate activated or answered.

## Partner prompts (per-player setting)

- A prompt **belongs** to the teammate who started the action: who chose the summon, activation
  or attack, or activated that chain link. That covers its costs, targets, duelist choices and
  resolution prompts.
- A "chain?" window (and "use this effect?") belongs to whoever has a card to use in it: the holder
  of a hand card, the duelist who played a card on the field, the owner of a card in the GY or
  banished. If several teammates have one, all of them are asked.
- When another team's effect makes your team choose among one duelist's hand, Deck or Extra Deck
  cards, the prompt belongs to that duelist.
- The Main Phase and Battle Phase action menus always go to every teammate.
- The **Partner prompts** button (ON by default) decides whether *you* also see prompts that
  belong to your teammate. It only changes what you see; your teammate has their own setting.
  - ON: you get them too, and the first of you to answer wins.
  - OFF: you see "Waiting for [name]…" and the duel waits for your teammate.
  - Switching it during a duel also applies to the prompt that is open right now.
- If the owner hasn't answered within **30 seconds**, the prompt is offered to the teammate too.

## Undo

- During its own turn, while its action menu is open, the turn team can press **Undo**.
- It happens at once, without asking anybody. The host can tick **Undo: ask opponents** when making the
  room; then the opponents are asked to **accept or reject**, and the first answer decides.
- The duel goes back to just before the team's last action from the Main or Battle
  Phase action menu (the whole summon, activation or attack, with its chain and every prompt).
  Only actions from the current turn can be undone, one at a time.
- Because the engine is deterministic, redoing the same action gives the same results (same
  shuffles, coin flips and draws).
- How it works: the server rebuilds the duel from its seed, cards and every answer except the
  undone ones, then every client clears its field and catches up on the rewound duel.

## What you can look up during a duel

- **Point at a team's name** to see the total ATK of its monsters in Attack Position, and everything that
  restricts the team or one of its duelists right now ("can only Special Summon DARK monsters", ...),
  with the card it comes from.
- **Chain off** lasts until your team's next turn begins; then it goes back to the normal setting.

## Compatibility and updates

- Players install the team-play build. Card scripts and databases keep updating from the
  official repositories as usual.
- The official engine (ocgcore) is **not** taken from the repositories, because it lacks team
  play. New official engine changes must be merged into our engine by hand, so newly
  released cards that need new engine features keep working.
- Later: explore letting official clients join a hosted team-play room.

## Winning and losing

- A team loses when its shared LP reaches 0.
- A team loses when **any** of its duelists must draw from an empty Deck.

## Three or four teams (3-way, 4-way)

Three or four teams of 1 to 3 duelists on one field. Everything else in this document still applies, with
"the opponent" meaning every opposing team.

**Hosting.** Choose *3-way* or *4-way* in the Mode menu. All teams have the same size. There are no
WindBots.

**Who goes first.** Every team rolls a die. If teams tie for the highest roll, only those teams roll
again, until one is highest. That team picks the whole turn order: who goes first, second and so on (any
of its duelists may answer, the first complete answer counts). The teams then sit clockwise around the
board in that order. A rematch rolls again.

**Board, 3 teams.** A triangle: your team at the bottom, the next team at the upper left, the one after it at
the upper right. Each team has 5 Monster Zones, 5 Spell & Trap Zones and a Field Zone. Each of the 3
Extra Monster Zones is shared by the two teams next to it.

**Board, 4 teams.** A square: your team at the bottom, then clockwise left, top and right. Each of the 4
Extra Monster Zones is shared by two neighbours. Teams opposite each other share none.

A panel shows each team's LP, duelists,
time, turn and Battle Token.

**Attacks**
- You can only attack a team that has already had a turn.
- You can attack a team directly when it controls no monsters and has no Battle Token.
- **Battle Token:** a team that was attacked (even if the attack was negated) gets one at the end of
  that turn. It stops every direct attack on that team, but not attacks on its monsters and not
  effect damage. It is lost in that team's own next End Phase (also when their turn is skipped).

**Responses.** Going backwards in turn order from whoever acted last. The chain resolves once every
team has passed in a row.

**Effects**
- An effect that reacts to something hits only the team that did it. Other effects hit every
  opposing team; amounts are added up, and what you gain you gain once.
- Conditions are checked for each opposing team separately. One team meeting the condition is enough to
  use the card, and then "your opponent" means only the teams that met it when the card was used.
  The others are not targeted, hit or restricted by it.
  - *Evenly Matched*: every opposing team with more cards than you banishes down to your number.
    A team with fewer or no cards does not stop you and loses nothing.
  - *Nibiru*: one opposing team must have summoned 5 or more monsters itself; 3 by one team and 2 by
    another do not count together. The face-up monsters of every team are tributed, including yours and
    those of teams that did not summon 5. Every opposing team that lost monsters this way gets its own
    Token, with the combined original ATK and DEF of the monsters that team lost.
- A card that follows up on what one team did stays with that team. *Droll & Lock Bird* can be used in
  response to any opposing team adding a card, and stops only that team.
- "Your opponent chooses": the team whose cards they are chooses. If several opposing teams have cards to
  choose from, each chooses among its own. *Exosister Betrayal*: "your opponent banishes 1 of them" is
  asked of the team whose monsters were sent to the GY.
- "Each player can" and "your opponent can": every team is asked on its own, in turn order, and only if it
  has something to use. Everyone who says yes does it. *Dark Magical Curtain*: each team with a DARK
  Spellcaster may summon one.
  - If one "yes" stops the effect or replaces it ("your opponent can discard 1 card to negate this"), the
    opponents are asked in turn until one says yes.
  - About a targeted card, only the team that controls it is asked.
- Cards that look at what both players did ("if a Spell was activated this turn", "3 or more attacks were
  declared this turn", "both players take damage") count every team, whoever's turn it is: *Verre, the Maid of
  Endymion*, *Lady Labrynth*, *Sangen Kaiho*, *You're Finished*.
- "The difference between the players' LP" (*Number 35: Ravenous Tarantula*) is the largest one between you and an
  opponent.
- *Final Countdown* counts 20 turns of the duel, whoever plays them.
- Effects between two players (*Creature Swap*, *Ante*, *Subspace Battle*): you pick which opponent takes part.
- "Target 1 card" is one card in total.
- "Your opponent's next turn" is the next turn of any opposing team.
- Cards tributed for a cost all come from one team.

**Leaving the duel**
- A team is out at 0 LP, or when one of its duelists cannot draw. The cards in its hands, Decks,
  Extra Decks and on its field leave without triggering anything. The last team left wins.
- **Its GY and banished cards stay.** The other teams can still use them: summon them, target them, count
  them. The effects of those cards themselves do nothing while they lie there. Such a card that would go
  back to a hand, Deck or Extra Deck of the team that is out leaves the duel.
- Surrendering or running out of time takes your whole team out. If one duelist disconnects, the
  teammates play on; when all have left, the team is out.
- A duelist who is out may leave, except the host: the duel runs in the host's game.
- After a duel somebody left, the room closes instead of asking for a rematch.

**Undo** works as with two teams. If the room asks opponents, it needs a yes from every opposing team still
in the duel. It also works after a team has left.

**Looking around the board.**
- **Full field** shows every team, **My field** only yours (buttons left of the board).
- Click a team's name panel to show only that team's field; click it again for the full field.
- Zoom with the mouse wheel (around the cursor) or the **+** and **-** buttons; move the board by
  dragging it with the left or middle mouse button.
- Keys: **0** full field, **1** to **4** that team's field, **+** and **-** zoom.
- If you have to choose something that is out of sight, the view moves to it and goes back afterwards.

## Architecture (Option B)

- `ocgcore` keeps 2 players. Hand, Deck and Extra Deck cards carry a **duelist index**.
  Each card also remembers which duelist's Deck it started in (its **owner duelist**).
  Today's `field::tag_swap` (stored-lists swap at turn start) is disabled for this mode.
- Each chain link stores a **scope** for each team: *one duelist* or *team-wide*.
  - The scope comes from where the effect was activated (`chain::triggering_location`) and
    from the duelist choices made at activation.
  - The core already records activation location the way rule 1 vs 2 needs:
    - Spells and Traps from the hand are moved to the field first. `set_triggering_state` is
      then called again, so the recorded location is the field (`processor.cpp` ~3689–3698).
    - Hand effects record `LOCATION_HAND` before any cost is paid.
  - Every core lookup of a hand, Deck or Extra Deck for a team (about 160 uses of
    `list_hand/list_main/list_extra`, mostly in `field.cpp`) is filtered by that scope.
  - Existing card scripts work unchanged.
- Server (`edopro/gframe/generic_duel.cpp`) sends prompts to both teammates and accepts
  the first valid response.
- Client shows two hands plus two Deck/Extra Deck piles per side, and the hand-view toggle.

## Implementation status

### Milestone 1: both hands live (done, waiting on a LAN test)
- **Host:** the **Mode** menu on the host screen starts on Team Play. Tag and Relay are the official modes.
- **Core** (`DUEL_TEAM_PLAY`):
  - Each card is tagged with its duelist.
  - Each duelist draws a 5-card opening hand. The first team skips the turn-1 draw. After that, both duelists on the turn team draw.
  - The hand size limit applies to each duelist separately.
  - A team loses when either duelist must draw from an empty Deck.
  - `tag_swap` is off.
- **Server:**
  - Every prompt goes to both teammates. The first answer is used, and the teammate's prompt is closed.
  - A late answer that was already in flight gets dropped (`CTOS_TEAM_SYNC` handshake).
- **Client:** each duelist sees their own hand by default. The **Hand** button cycles *Mine → Partner → Both*; with Both, each hand is shown as its own group. You can only hover or click the cards on display. Observers and replays always show the whole team hand.
- **Test:** `tests/run_core_test.ps1` runs a headless team-play duel and checks draws, the hand size limit and deck-out.

### Milestone 2: effect scope (in progress)
- **Owner duelist (done):** each card remembers which duelist's Deck it started in. When a card
  enters a hand, Deck or Extra Deck:
  - if a duelist was chosen for the move, it goes to that duelist;
  - if it moves between one team's private zones (draw, search, hand to Deck), it keeps its duelist;
  - otherwise (from the field, GY or banished) it returns to its owner duelist.
  The choice is a per-team override in the core (`team_dest_duelist`). The duelist-choice prompt
  will set it. For now only the test hook `Debug.SetTeamDestDuelist(team, duelist)` does.
- **Shuffling (no change needed):** each duelist's Deck is the cards carrying their tag, in list
  order. Shuffling the whole list gives each duelist an independently shuffled Deck, and
  "top of Deck" for a duelist is their last tagged card.
- **Effect scope, rule 1 (done):** `field::team_scope(team)` gives the duelist the current effect
  is bound to, from `core.reason_effect`:
  - a chain link being activated or resolved uses where it was activated and the card's duelist
    at that moment (`chain::triggering_duelist`), so a hand trap that discards itself as a cost
    stays bound;
  - before a chain link exists (activation checks) and for continuous effects, it uses where the
    card is now; activating a Spell/Trap card itself is always team-wide.
  Searches, counts and selections (`filter_matching_card`, `filter_field_card`: e.g.
  `GetMatchingGroup`, `IsExistingMatchingCard`, `GetFieldGroupCount`, `SelectMatchingCard`,
  `DiscardHand`) skip the other duelist's hand, Deck and Extra Deck.
- **Top/bottom of the Deck (done):** milling, `GetDecktopGroup`/`GetDeckbottomGroup`,
  `ConfirmDecktop`, Extra Deck top, Sort Decktop, `IsPlayerCanDraw(count)`, the discard-Deck
  checks and effect draws act on **one duelist's Deck**: the scoped duelist; else the chosen
  duelist; else (until the choice prompt exists) the duelist with more cards. The core moves that
  duelist's cards to the top (or bottom) of the shared list first. Each duelist's own order is
  unchanged, so this does not change the game.
- **Test:** the core test checks a duelist choice, return to owner, and a hand effect's scope
  (sees 7 of 13 hand cards and 14 of 15 Deck cards, mills from its own duelist's Deck).

- **Duelist choice (done):** when a chain link is activated (after costs and targets), the core
  reads the effect's operation info and asks the activating team, either teammate, which duelist
  it applies to:
  - **own team** (rules 1 and 2): only for team-wide effects (not activated from a hand) that draw
    (`CATEGORY_DRAW`), mill (`CATEGORY_DECKDES`), or add/return cards to the hand or Deck
    (`CATEGORY_TOHAND`/`CATEGORY_TODECK`) from the GY or banished;
  - **opposing team** (rule 3): for any effect that makes that team discard (`CATEGORY_HANDES`),
    draw or mill.
  The prompt is an option window ("Red: name" / "Blue: name"). The choice is announced to everyone
  ("Your choice / Your opponent's choice: [Blue: name]") and stored on the chain link
  (`chain::team_choice`). For the rest of that link (cost, target and resolution), for that team:
  - its hand, Deck and Extra Deck are limited to the chosen duelist (either team);
  - draws, mills and Deck-top effects use the chosen duelist's Deck;
  - cards moving into its hand or Deck go to the chosen duelist.
  The server sends every duelist's name to all clients and observers at duel start
  (`MSG_TEAM_INFO`); the client turns them into the option strings (`TEAM_DUELIST_DESC`).
- **Asked when first needed (done):** if a team-wide chain link has no choice yet, the core asks
  (`Processors::TeamChooseDuelist`) just before `Duel.Draw`, `Duel.DiscardDeck` (also as a cost),
  `Duel.SortDecktop/SortDeckbottom`, `Duel.ConfirmDecktop`, and `Duel.SendtoHand/SendtoDeck` of
  cards from the GY or banished. A choice made during the cost is reused at activation, so there
  is never a second prompt for the same team.
- **Tests:** `teamplay_core_test` (a both-players draw: both prompts, both announcements, draws
  from the chosen Decks) and `teamplay_choice_test` (a mill cost like Card Trooper asks once;
  a reveal-top effect with no operation info like Pot of Duality asks at the reveal; a
  Card Destruction-like effect makes only one chosen duelist per team discard and redraw).

### Known gaps (still to do in Milestone 2)
- **Some reads have no choice point.** Effects that only *look* (e.g. at the opponent's hand)
  or read the Deck top through `GetDecktopGroup` before anything above runs, and effects that
  are not chain links (continuous effects), never prompt. They fall back to team-wide access,
  the owner duelist, or the duelist with more cards.
- **Choice is per team, per chain link.** An effect that adds two cards to the hand puts both
  with the same duelist.
- **Replays:** the "Red/Blue: name" strings come from `MSG_TEAM_INFO`, which is not in the replay
  stream, so replays show unknown strings for the choice.
- **Core code that reads the hands directly, not through the search functions:** Fusion and
  Ritual material lists, Tribute lists from the hand, random hand discards. These still see the
  whole team hand.
- **Reversed Deck display:** the face-up top card of a reversed Deck is shown for the combined list.
- **Client:**
  - shows one Deck pile and one Extra Deck pile with combined counts;
  - is not told when the core reorders a team's Deck list. This is harmless today because Deck
    cards are anonymous, but the red/blue per-duelist piles will need it.
- **Replays:** not tested.
