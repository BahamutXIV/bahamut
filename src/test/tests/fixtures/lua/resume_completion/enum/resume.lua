-- Fixture for ResumeGlobalWith* completion handling: a global that returns a
-- value instead of yielding. Resuming it should be a completion, not a failure.
function returnsFromResume(value)
    return value + 1
end
