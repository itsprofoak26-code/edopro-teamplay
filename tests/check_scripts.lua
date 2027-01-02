-- Adapts every card script for three teams as the engine does (Duel.AdaptScript) and checks that it still
-- is valid Lua. tests\bin\lua.exe is ocgcore\lua\src compiled as C++ without luac.c. With a folder as second argument the changed scripts are written there, and their
-- numbers to tests/bin/each.txt. Run: tests\bin\lua.exe tests\check_scripts.lua <list of scripts> [folder]
local function any() return 0 end
local stub={__index=function(t,k) local f=function() return 0 end rawset(t,k,f) return f end}
Duel,Card,Group,Effect=setmetatable({},stub),setmetatable({},stub),setmetatable({},stub),setmetatable({},stub)
bit={extract=any}
Duel.GetTeams=function() return {8,9,10} end
Duel.SelectEffect=any
local source=assert(io.open("ocgcore/teams_script.inc","rb")):read("a"):gsub("\r\n","\n")
local text=source:match('^.-(R"lua%(.*)$'):gsub('%)lua" TEAMS_NUMBER%(.-%) R"lua%(',"0"):gsub('%)lua"%s*R"lua%(',""):gsub('^R"lua%(',""):gsub('%)lua".-$',"")
assert(load(text,"teams"))()
local count,changed,bad=0,0,0
local numbers=arg[2] and io.open("tests/bin/each.txt","w")
for path in io.lines(arg[1]) do
	local f=io.open(path,"rb")
	local before=f:read("a") f:close()
	local ok,after=pcall(Duel.AdaptScript,before,path)
	count=count+1
	local valid,message=load(before,"=before")
	if not ok then bad=bad+1 print(path,after)
	elseif valid then
		valid,message=load(after,"="..path)
		if not valid then bad=bad+1 print(message) end
	end
	if ok and (after:find("_opp",1,true) or after:find("EachOpposing",1,true)) then
		changed=changed+1
		if arg[2] then local out=io.open(arg[2].."/"..path:match("[^/\\]*$"),"wb") out:write(after) out:close() numbers:write(path:match("c(%d+)%.lua$").."\n") end
	end
end
if numbers then numbers:close() end
print(count.." scripts, "..changed.." repeated for each opponent, "..bad.." broken")
os.exit(bad==0 and 0 or 1)
