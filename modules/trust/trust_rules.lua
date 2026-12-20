-----------------------------------
-- Trust rules
-- Pure data and functions for the trust module: personas, classes and jobs,
-- hire limits, talk lines and the char var encoding. No engine access, so the
-- module test runs it in a bare Lua state.
-----------------------------------

local rules = {}

rules.MAX_HIRES = 7
rules.MAX_LEVEL = 50
rules.JOB_MIN_LEVEL = 30
rules.VAR_PREFIX = 'Trust_Hire'
rules.ACCOUNT = 'trust_personas'

-- Classes a persona can take up, and the jobs that fight as one of them.
rules.classes =
{
    [2]  = { id = 2, abbreviation = 'PGL', name = 'pugilist' },
    [3]  = { id = 3, abbreviation = 'GLA', name = 'gladiator' },
    [4]  = { id = 4, abbreviation = 'MRD', name = 'marauder' },
    [7]  = { id = 7, abbreviation = 'ARC', name = 'archer' },
    [8]  = { id = 8, abbreviation = 'LNC', name = 'lancer' },
    [22] = { id = 22, abbreviation = 'THM', name = 'thaumaturge' },
    [23] = { id = 23, abbreviation = 'CNJ', name = 'conjurer' },
}

rules.jobs =
{
    [15] = { id = 15, abbreviation = 'MNK', name = 'monk', classId = 2 },
    [16] = { id = 16, abbreviation = 'PLD', name = 'paladin', classId = 3 },
    [17] = { id = 17, abbreviation = 'WAR', name = 'warrior', classId = 4 },
    [18] = { id = 18, abbreviation = 'BRD', name = 'bard', classId = 7 },
    [19] = { id = 19, abbreviation = 'DRG', name = 'dragoon', classId = 8 },
    [26] = { id = 26, abbreviation = 'BLM', name = 'black mage', classId = 22 },
    [27] = { id = 27, abbreviation = 'WHM', name = 'white mage', classId = 23 },
}

-- The recruiter menu order, which is also the order a recruiter cycles a
-- hired persona through when the client menu is off.
rules.classOrder = { 3, 2, 4, 8, 7, 23, 22 }

-- Client menu answer -> class. Answer 1 is Quit.
rules.menuClass = { [2] = 3, [3] = 2, [4] = 4, [5] = 8, [6] = 7, [7] = 23, [8] = 22 }

-- {class} in a line is replaced by the class name.
rules.personas =
{
    {
        id = 1,
        name = 'Aldric Ironhand',
        key = 'aldric',
        race = 'Hyur Midlander male',
        defaultClass = 3,
        lines =
        {
            greet      = "Aldric Ironhand, sellsword. Steel's sharp and my shield arm's rested. Need a hand out there?",
            hired      = 'Glad to be of use. Lead the way.',
            greetHired = "Still with you. Want me to take up something other than the {class}'s trade?",
            change     = "A {class}, then. I'll manage.",
            same       = "I'm already fighting as a {class}.",
            dismiss    = 'Another time, then. You know where to find me.',
        },
    },
    {
        id = 2,
        name = 'Brakka Stonejaw',
        key = 'brakka',
        race = 'Roegadyn Sea Wolf male',
        defaultClass = 4,
        lines =
        {
            greet      = 'Brakka Stonejaw. Hit hard, hit first, drink after. You hiring?',
            hired      = 'Ha! Point me at something big.',
            greetHired = "What, the {class}'s work not good enough for you?",
            change     = 'Fine, fine. A {class} it is.',
            same       = "I'm a {class} already, friend.",
            dismiss    = 'Off with you, then. The Wench keeps a stool warm for me.',
        },
    },
    {
        id = 3,
        name = 'Ysolde Thornmere',
        key = 'ysolde',
        race = 'Elezen Wildwood female',
        defaultClass = 23,
        lines =
        {
            greet      = 'Ysolde Thornmere. The elementals have been restless of late. If you mean to venture out, I would walk with you.',
            hired      = 'Then let us go. Do try not to stand in the fire.',
            greetHired = 'Do you need something other than a {class} at your side?',
            change     = 'As you wish. I will fight as a {class}.',
            same       = 'I already walk the path of the {class}.',
            dismiss    = 'May the Twelve keep you until we meet again.',
        },
    },
    {
        id = 4,
        name = "R'zhanna Qoht",
        key = 'rzhanna',
        race = "Miqo'te Seeker of the Sun female",
        defaultClass = 7,
        lines =
        {
            greet      = "R'zhanna Qoht. My bow's strung and my tail's restless. Got something worth hunting?",
            hired      = 'Ha! Try to keep up.',
            greetHired = 'Bored of me as a {class} already?',
            change     = "A {class}? Fine, I'll play.",
            same       = 'Already a {class}, silly.',
            dismiss    = "Off I go. Don't get eaten.",
        },
    },
    {
        id = 5,
        name = 'Fufuzoro Nazoro',
        key = 'fufuzoro',
        race = 'Lalafell Dunesfolk male',
        defaultClass = 22,
        lines =
        {
            greet      = 'Fufuzoro Nazoro, thaumaturge of some renown. You may have the honor of my company... for a modest fee, naturally.',
            hired      = 'A wise investment, I assure you.',
            greetHired = "Shall I demonstrate a craft other than the {class}'s?",
            change     = "A {class}? Child's play.",
            same       = 'I am a {class} already.',
            dismiss    = 'Hmph. Your loss, I daresay.',
        },
    },
    {
        id = 6,
        name = 'Gaspard Nightveil',
        key = 'gaspard',
        race = 'Elezen Duskwight male',
        defaultClass = 8,
        lines =
        {
            greet      = 'Gaspard. I hunt the dark places the wood folk avoid. If your road leads there, my spear is yours.',
            hired      = "Lead. I'll watch your back.",
            greetHired = "You would have me set aside the {class}'s ways?",
            change     = 'A {class}, then.',
            same       = 'I am already a {class}.',
            dismiss    = 'Until the shadows meet again.',
        },
    },
    {
        id = 7,
        name = 'Liesl Brannagh',
        key = 'liesl',
        race = 'Hyur Midlander female',
        defaultClass = 2,
        lines =
        {
            greet      = 'Liesl Brannagh! Fists, feet, the odd chair if it comes to that. Want a hand? Two, even?',
            hired      = "Let's go knock some heads!",
            greetHired = 'Need me as something other than a {class}?',
            change     = 'A {class}? Sure, why not!',
            same       = 'Already a {class}, love.',
            dismiss    = 'Aw. Call me if it gets rowdy!',
        },
    },
}

rules.cities = { limsa = true, gridania = true, uldah = true }

-- Class level reached -> companions allowed.
rules.limits = { { 5, 1 }, { 20, 2 }, { 25, 3 }, { 30, 4 }, { 50, 7 } }

-----------------------------------
-- Lookup
-----------------------------------

-- Lowercase, apostrophes dropped, other punctuation read as a space.
local function normalize(text)
    local lowered = string.lower(tostring(text or ''))
    lowered = string.gsub(lowered, "['`]", '')
    lowered = string.gsub(lowered, '[^%w]+', ' ')
    lowered = string.gsub(lowered, '^%s+', '')
    return (string.gsub(lowered, '%s+$', ''))
end

rules.normalize = normalize

function rules.getPersona(personaId)
    for _, persona in ipairs(rules.personas) do
        if persona.id == personaId then
            return persona
        end
    end

    return nil
end

-- A persona is identified by its display name, which is the character name
-- the trust is spawned from.
function rules.personaByName(name)
    for _, persona in ipairs(rules.personas) do
        if persona.name == name then
            return persona
        end
    end

    return nil
end

-- Matches the full name or the first name, ignoring case and apostrophes.
function rules.findPersona(text)
    local wanted = normalize(text)
    if wanted == '' then
        return nil
    end

    for _, persona in ipairs(rules.personas) do
        local full = normalize(persona.name)
        local first = string.match(full, '^(%S+)')
        if wanted == full or wanted == first then
            return persona
        end
    end

    return nil
end

-- The persona a recruiter placement belongs to: trust_<first name>_<city>.
function rules.recruiterPersona(uniqueId)
    local key, city = string.match(tostring(uniqueId or ''), '^trust_(%l+)_(%l+)$')
    if not key or not rules.cities[city] then
        return nil
    end

    for _, persona in ipairs(rules.personas) do
        if persona.key == key then
            return persona.id
        end
    end

    return nil
end

function rules.isClassOrJob(id)
    return rules.classes[id] ~= nil or rules.jobs[id] ~= nil
end

-- Accepts an abbreviation, a name or an id for a class or a job. Returns nil
-- for anything a persona cannot take up.
function rules.parseClass(text)
    local wanted = normalize(text)
    if wanted == '' then
        return nil
    end

    local number = tonumber(wanted)
    if number and rules.isClassOrJob(number) then
        return number
    end

    for _, group in ipairs({ rules.classes, rules.jobs }) do
        for id, entry in pairs(group) do
            if wanted == string.lower(entry.abbreviation) or wanted == entry.name then
                return id
            end
        end
    end

    return nil
end

function rules.className(id)
    local entry = rules.classes[id] or rules.jobs[id]
    return entry and entry.name or 'adventurer'
end

function rules.baseClass(id)
    local job = rules.jobs[id]
    if job then
        return job.classId
    end

    return rules.classes[id] and id or nil
end

-- Resolves a hired class or job at a level to the spawn's class id and job id.
-- A job needs JOB_MIN_LEVEL. Below it the persona fights as the job's class with
-- job id 0.
function rules.resolveClass(id, level)
    local job = rules.jobs[id]
    if job then
        if (tonumber(level) or 0) >= rules.JOB_MIN_LEVEL then
            return job.classId, id
        end

        return job.classId, 0
    end

    if rules.classes[id] then
        return id, 0
    end

    return nil, nil
end

-- The class after id in the recruiter order. A job cycles from its class.
function rules.nextClass(id)
    local current = rules.baseClass(id)
    for index, classId in ipairs(rules.classOrder) do
        if classId == current then
            return rules.classOrder[index % #rules.classOrder + 1]
        end
    end

    return rules.classOrder[1]
end

-- Splits "<persona words> [class]" into a persona text and an optional class
-- id. A final word that names a class or job is the class.
function rules.splitPersonaAndClass(text)
    local words = {}
    for word in string.gmatch(tostring(text or ''), '%S+') do
        words[#words + 1] = word
    end

    -- The longest class suffix wins, so "white mage" is a class of two words.
    for take = math.min(2, #words - 1), 1, -1 do
        local classId = rules.parseClass(table.concat(words, ' ', #words - take + 1))
        if classId then
            for _ = 1, take do
                words[#words] = nil
            end

            return table.concat(words, ' '), classId
        end
    end

    return table.concat(words, ' '), nil
end

-----------------------------------
-- Levels and limits
-----------------------------------

-- The trust level: the leader's current class level, kept to 1..50.
function rules.trustLevel(classLevel)
    local level = math.floor(tonumber(classLevel) or 1)
    return math.max(1, math.min(rules.MAX_LEVEL, level))
end

function rules.limitForLevel(level)
    local allowed = 0
    for _, step in ipairs(rules.limits) do
        if (tonumber(level) or 0) >= step[1] then
            allowed = step[2]
        end
    end

    return allowed
end

-- The next class level that raises the limit, or nil at the top step.
function rules.nextLimitLevel(level)
    for _, step in ipairs(rules.limits) do
        if (tonumber(level) or 0) < step[1] then
            return step[1]
        end
    end

    return nil
end

local function companions(count)
    return count == 1 and '1 companion' or string.format('%d companions', count)
end

rules.companions = companions

-- The refusal for a hire when count companions are already kept.
function rules.limitMessage(level, count)
    local allowed = rules.limitForLevel(level)
    if allowed == 0 then
        return string.format('You must be level %d to hire a companion.', rules.limits[1][1])
    end

    local nextLevel = rules.nextLimitLevel(level)
    if nextLevel then
        return string.format('At level %d you can bring %s. Reach level %d to bring more.',
            level, companions(allowed), nextLevel)
    end

    return string.format('You already have %s, the most you can bring.', companions(count))
end

-- Notice for a hire that leaves the party because the level no longer carries it.
function rules.benchMessage(name, level)
    local allowed = rules.limitForLevel(level)
    if allowed == 0 then
        return string.format('%s leaves your party: companions need you at level %d.', name, rules.limits[1][1])
    end

    return string.format('%s leaves your party: at level %d you can bring %s.', name, level, companions(allowed))
end

-----------------------------------
-- Talk lines
-----------------------------------

function rules.line(persona, key, classId)
    local text = persona.lines[key] or '...'
    return (string.gsub(text, '{class}', function() return rules.className(classId) end))
end

-----------------------------------
-- Char var encoding
-----------------------------------

-- One int32 per slot: persona id * 100 + class or job id. Zero is an empty slot.
function rules.encodeHire(personaId, classId)
    return personaId * 100 + classId
end

-- Returns persona id and class or job id, or nil for an empty or unknown slot.
function rules.decodeHire(value)
    value = tonumber(value) or 0
    if value <= 0 then
        return nil
    end

    local personaId = math.floor(value / 100)
    local classId = value - personaId * 100
    if not rules.getPersona(personaId) or not rules.isClassOrJob(classId) then
        return nil
    end

    return personaId, classId
end

function rules.slotVar(slot)
    return rules.VAR_PREFIX .. slot
end

-- Reads the ordered hires through getVar(name) -> integer. Empty, unknown and
-- repeated personas are skipped, so the result is a compact list.
function rules.readHires(getVar)
    local hires = {}
    local seen = {}
    for slot = 1, rules.MAX_HIRES do
        local personaId, classId = rules.decodeHire(getVar(rules.slotVar(slot)))
        if personaId and not seen[personaId] then
            seen[personaId] = true
            hires[#hires + 1] = { personaId = personaId, classId = classId }
        end
    end

    return hires
end

-- Writes every slot through setVar(name, value), clearing the unused ones.
function rules.writeHires(hires, setVar)
    for slot = 1, rules.MAX_HIRES do
        local hire = hires[slot]
        setVar(rules.slotVar(slot), hire and rules.encodeHire(hire.personaId, hire.classId) or 0)
    end
end

function rules.findHire(hires, personaId)
    for index, hire in ipairs(hires) do
        if hire.personaId == personaId then
            return hire, index
        end
    end

    return nil, nil
end

return rules
