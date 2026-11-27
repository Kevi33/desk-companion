--[[
Desk Companion: zeigt den Render-Fortschritt von DaVinci Resolve am Display
(Balken mit Prozent und Restzeit, Glocke wenn fertig).

Einmal pro Resolve-Sitzung starten: Arbeitsbereich > Skripte > Desk Companion Render-Balken
(englisch: Workspace > Scripts). Das Skript läuft dann im Hintergrund, bis Resolve beendet wird,
und schreibt jede Sekunde den Stand in %TEMP%\desk_companion_resolve.json – die Bridge liest
diese Datei. Es sendet nichts ins Netz und ändert nichts an Projekten.
]]

local resolve = Resolve()
local path = (os.getenv("TEMP") or os.getenv("TMP") or ".") .. "\\desk_companion_resolve.json"

local function esc(s)
	s = tostring(s or "")
	s = s:gsub("\\", "\\\\"):gsub('"', '\\"'):gsub("[%c]", " ")
	return s
end

local function write(t)
	local f = io.open(path, "w")
	if not f then return end
	f:write(string.format(
		'{"t":%d,"rendering":%s,"pct":%s,"eta_ms":%s,"project":"%s","job":"%s","status":"%s"}',
		os.time(), t.rendering and "true" or "false", tostring(t.pct or -1), tostring(t.eta or -1),
		esc(t.project), esc(t.job), esc(t.status)))
	f:close()
end

print("Desk Companion: Render-Balken aktiv – laeuft bis Resolve beendet wird.")
local lastJob = ""
while true do
	local state = { rendering = false }
	local ok = pcall(function()
		local pm = resolve:GetProjectManager()
		local project = pm and pm:GetCurrentProject()
		if not project then return end
		state.project = project:GetName()
		local jobs = project:GetRenderJobList() or {}
		local rendering = project:IsRenderingInProgress()
		for _, job in pairs(jobs) do
			local id = job.JobId or job["JobId"]
			local st = id and project:GetRenderJobStatus(id)
			if st then
				local status = st.JobStatus or st["JobStatus"] or ""
				local name = job.TimelineName or job.RenderJobName or job.OutputFilename or "Render"
				if status == "Rendering" then
					state.rendering = true
					state.pct = st.CompletionPercentage or 0
					state.eta = st.EstimatedTimeRemainingInMs or -1
					state.job = name
					state.status = status
					lastJob = id
				elseif id == lastJob and not rendering then
					state.job = name
					state.status = status          -- "Complete", "Failed", "Cancelled"
					state.pct = st.CompletionPercentage or 0
				end
			end
		end
	end)
	if not ok then state = { rendering = false, status = "" } end
	write(state)
	bmd.wait(1)
end
