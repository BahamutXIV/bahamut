# Player titles

A title is available once the player collects it at an achievement NPC, as
[achievements](achievements.md#rewards) describes. Completion alone does not
make it available, and collection does not select it. Selection accepts an available title ID or zero to clear it, using the
authenticated character's saved achievements. Script and GM selection use
the same transaction owner.

A listed achievement holds its title on an unlisted parent row. Collecting the
title makes it available, and the server sends `0x019E` with the
parent id, which adds the title without a popup or log line. The completed list
sent to the client sets the parent row's bit only for a collected title. No
parent completion is saved and no points are added. The parent joins are established by
`xivl-decomp:docs/script/player-achievement-titles.md`, "`_hasAchievementTitle`
argument boundary", and
`xivl-decomp:docs/script/achievement-reward-parents-and-list-steps.md`, "Reward
parents". That retail sent `0x019E` with the parent id at collection is
INFERRED.

The server saves `chara.current_title` before changing live state or sending
the actor-addressed `0x019D`. The requester and visible peers that already know
the actor receive the saved title, including zero. Peer delivery uses the
existing visibility audience and each receiver's pending-send queue. Only an
Applied selection emits the runtime event that publishes to peers. Selecting the
title already stored is Applied without a write and republishes it.

Login, zone-in and a new peer spawn send that same stored selection only when
it is nonzero. Zero or a cleared title sends no `0x019D` at spawn because the
client constructor initializes selected state to zero. Invalid saved titles
are saved as zero before admission exposes the character. The constructor
`0x006ED720` is documented in
`xivl-decomp:docs/script/player-achievement-titles.md`, "Selected title and Lua
API dispatch".

A refused selection sends the stored value only to the requester. A save
failure holds further selections and sends nothing until reload proves the
stored value. Reload resends only to the requester. An earned achievement
notice leaves the selected title unchanged.

The eight-byte selected-title payload contains the numeric title ID followed
by a zero dword. The client owns localized text and presentation. The receiver
changes selected state without unlocking a title, as established by
`xivl-decomp:docs/script/player-achievement-titles.md`, "Native request and
incoming state" and "Display consumers and limits". Persistence and audience
are server policy.

Manual client acceptance must check that selection, clearing, refusal, relog
and a newly visible peer refresh the local status header and another player's
profile. Native packet tests do not establish widget refresh timing.
