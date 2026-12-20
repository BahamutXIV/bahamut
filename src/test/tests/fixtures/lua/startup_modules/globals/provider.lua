if rejectProvider then
    error('provider rejected')
end

provider = provider or {}
providerLoads = (providerLoads or 0) + 1
local version = providerLoads

function provider.value()
    return version
end

return provider
