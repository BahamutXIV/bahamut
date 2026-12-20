-- Loads the real content base, then declares the traits two probe areas use.
dofile('scripts/globals/interaction/content.lua')

-- A declared script is the path as given, ahead of the create call's script.
Content.declare('LifecycleRouted', { script = 'instances/quests/Probe/LifecycleRoutedScript' })
Content.declare('LifecycleExclusive', { exclusive = true })
Content.declare('LifecycleNoTrusts', { noTrusts = true })
-- The fixture has no module path, so the require inside the real declaration is satisfied here.
package.loaded['globals/interaction/content'] = true
dofile('scripts/globals/no_trust_content.lua')
