retainedModule = require('globals/provider')

function readRetainedModule()
    return retainedModule.value()
end
retainedFunction = require('globals/provider_function')
