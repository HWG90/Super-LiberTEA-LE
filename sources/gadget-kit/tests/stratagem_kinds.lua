-- Stratagem kinds are enum indexes and shift when a game update inserts stratagems (8.0.0: Hover Pack 57 -> 60, and
-- 57 became Gas Mortar Sentry). Every kit row names its enum; its kind must be that enum's index in the 26926980
-- name table captured from game.dll +0x2211F50 (tools/fixtures/stratagem-names-26926980.txt).
local names,count={},0
for line in io.lines('tools/fixtures/stratagem-names-26926980.txt')do
    local i,name=line:match('^(%d+)\t(.+)$')
    if i then names[tonumber(i)]=name;count=count+1 end
end
assert(names[0]=='None' and names[count-1]=='Count' and count==169,'captured table: None, 167 kinds, Count')
local index={};for i,name in pairs(names)do assert(not index[name],'duplicate enum '..name);index[name]=i end
mod={require=function(path)return dofile(path)end}
local spawner=dofile('src/spawner/stratagems.lua')
local catalogue=dofile('src/loadout_catalogue.lua').stratagems
local function check(rows,what)
    local kinds,ids={},{}
    for _,row in ipairs(rows)do
        assert(type(row.enum)=='string',what..' row '..tostring(row.name)..' has no enum')
        assert(names[row.kind]==row.enum,('%s: %s kind %d is %s in 26926980, expected %s'):format(
            what,row.name,row.kind,tostring(names[row.kind]),row.enum))
        assert(not kinds[row.kind] and not ids[row.id],what..': duplicate kind or id at '..row.name)
        kinds[row.kind],ids[row.id]=true,true
    end
    return #rows
end
local a,b=check(spawner,'fifth slot'),check(catalogue,'loadout editor')
local by={};for _,row in ipairs(spawner)do by[row.name]=row end
assert(by['Hover Pack'].kind==60 and by['Hover Pack'].enum=='HoverpackBackpack' and by['Hover Pack'].id==73468749)
assert(by['Gas Mortar Sentry'].kind==57 and by['Gas Mortar Sentry'].enum=='TurretMortar_Gas')
-- The same stratagem carries the same kind in both catalogues.
local ck={};for _,row in ipairs(catalogue)do ck[row.id]=row.kind end
for _,row in ipairs(spawner)do assert(ck[row.id]==nil or ck[row.id]==row.kind,'catalogues disagree on '..row.name)end
print(('Stratagem kinds by name: %d fifth-slot and %d loadout rows match the 26926980 enum table (Hover Pack 60, Gas Mortar Sentry 57)'):format(a,b))
