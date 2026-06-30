// Dom Helper
function $(id) {
    return document.getElementById(id);
}

// Navigation Tab Handler
function setTab(tabId) {
    document.querySelectorAll(".tab").forEach(tab => tab.classList.remove("active"));
    document.querySelectorAll(".nav-btn").forEach(btn => btn.classList.remove("active"));
    $(tabId).classList.add("active");
    event.currentTarget.classList.add("active");
}

// Dark Mode Toggle
function toggleTheme() {
    document.body.classList.toggle("dark");
    localStorage.setItem("theme", document.body.classList.contains("dark") ? "dark" : "light");
}

// Notification Toast
function toast(message) {
    $("toastMsg").innerText = message;
    $("toast").classList.add("show");
    setTimeout(() => $("toast").classList.remove("show"), 3000);
}

// Check Upload File
function fileCheck() {
    if ($("file").files[0]) {
        $("file-txt").innerText = $("file").files[0].name;
        $("upBtn").disabled = false;
    }
}

// Initial Configuration States
let sensorTimer = null;
let statusTimer = null;
let currentSensorInterval = 2000;
let currentDbInterval = 60;
let currentDevName = "";
let currentNtpP = "";
let currentNtpS = "";

// Fetch Sensors Logic
function updateSensors() {
    fetch("/readings")
        .then(res => res.json())
        .then(data => {
            $("t-val").innerText = data.t.toFixed(2);
            $("t-bar").style.width = Math.min((data.t / 50) * 100, 100) + "%";
            $("h-val").innerText = data.h.toFixed(2);
            $("h-bar").style.width = Math.min(data.h, 100) + "%";
        })
        .catch(err => {});
}

// Fetch Device System Parameters
function updateSystem() {
    fetch("/status")
        .then(res => res.json())
        .then(data => {
            $("rssi").innerText = data.rssi + " dBm";
            $("uptime").innerText = Math.floor(data.up / 60000) + " mins";
            $("ver").innerText = "v" + data.ver;
            $("curr-ssid").innerText = data.ssid;
            
            let modeBadge = $("wifi-mode");
            if (data.mode === "AP") {
                modeBadge.className = "mode-badge mode-ap";
                modeBadge.innerText = "AP MODE";
            } else {
                modeBadge.className = "mode-badge mode-sta";
                modeBadge.innerText = "STATION";
            }
            
            let dbInd = $("db-ind");
            let dbTxt = $("db-txt");
            let dbStatus = $("db-status");
            
            if (data.db) {
                dbInd.classList.add("online");
                dbTxt.innerText = "Online";
                dbStatus.innerText = "Connected";
                dbStatus.className = "list-val db-status-ok";
            } else {
                dbInd.classList.remove("online");
                dbTxt.innerText = "Offline";
                dbStatus.innerText = "Disconnected";
                dbStatus.className = "list-val db-status-fail";
            }
            
            if (data.name !== currentDevName) {
                currentDevName = data.name;
                $("brand-txt").innerText = currentDevName;
                document.title = currentDevName + " Monitor";
                if (document.activeElement != $("devName")) {
                    $("devName").value = currentDevName;
                }
            }
            
            if (data.ntpP !== currentNtpP) {
                currentNtpP = data.ntpP;
                if (document.activeElement != $("ntpP")) {
                    $("ntpP").value = currentNtpP;
                }
            }
            
            if (data.ntpS !== currentNtpS) {
                currentNtpS = data.ntpS;
                if (document.activeElement != $("ntpS")) {
                    $("ntpS").value = currentNtpS;
                }
            }
            
            if (data.dbInt !== currentDbInterval) {
                currentDbInterval = data.dbInt;
                if (document.activeElement != $("dbIntervalInput")) {
                    $("dbIntervalInput").value = currentDbInterval;
                }
            }
            
            if (data.int !== currentSensorInterval) {
                currentSensorInterval = data.int;
                clearInterval(sensorTimer);
                sensorTimer = setInterval(updateSensors, currentSensorInterval);
                if (document.activeElement != $("intervalInput")) {
                    $("intervalInput").value = currentSensorInterval;
                }
            }
        })
        .catch(err => {});
}

// Firmware HTTP Upload
function upload() {
    let file = $("file").files[0];
    if (file) {
        $("progress").classList.remove("hidden");
        $("upBtn").disabled = true;
        
        let formData = new FormData();
        formData.append("update", file);
        
        let xhr = new XMLHttpRequest();
        xhr.upload.addEventListener("progress", function(e) {
            if (e.lengthComputable) {
                let percentage = Math.round((e.loaded / e.total) * 100);
                $("bar").style.width = percentage + "%";
                $("pct").innerText = percentage + "%";
            }
        });
        
        xhr.addEventListener("load", function() {
            if (xhr.status === 200) {
                toast("Update Success! Rebooting...");
                setTimeout(() => location.reload(), 5000);
            } else {
                toast("Update Failed!");
                $("upBtn").disabled = false;
            }
        });
        
        xhr.addEventListener("error", function() {
            toast("Error");
            $("upBtn").disabled = false;
        });
        
        xhr.open("POST", "/update");
        xhr.send(formData);
    }
}

// WiFi Scanner
function scan() {
    $("netList").style.display = "block";
    $("netList").innerHTML = '<div style="padding:10px;text-align:center">Scanning...</div>';
    
    fetch("/scan")
        .then(res => res.json())
        .then(networks => {
            let html = "";
            networks.forEach(net => {
                let signalQuality = net.r > -60 ? "good" : net.r > -75 ? "ok" : "bad";
                let lockIcon = net.e != 7 ? '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" class="i-l"><rect x="3" y="11" width="18" height="11" rx="2" ry="2"/><path d="M7 11V7a5 5 0 0 1 10 0v4"/></svg>' : "";
                
                html += `<div class="net-item" onclick="$('ssid').value='${net.s}';$('netList').style.display='none'">
                            <span>${net.s}</span>
                            <div style="display:flex;gap:5px;align-items:center">
                                ${lockIcon}
                                <span class="rssi-${signalQuality}">${net.r}dBm</span>
                            </div>
                         </div>`;
            });
            $("netList").innerHTML = html;
        })
        .catch(err => {
            $("netList").innerHTML = '<div style="padding:10px;text-align:center;color:red">Scan Failed</div>';
        });
}

// Settings Submission Logic
function save(event) {
    event.preventDefault();
    clearInterval(sensorTimer);
    clearInterval(statusTimer);
    
    let localInterval = parseInt($("intervalInput").value);
    if (localInterval < 100) localInterval = 100;
    let dbInterval = parseInt($("dbIntervalInput").value);
    
    let formData = new FormData($("cfgForm"));
    toast("Saving Settings...");
    
    fetch("/save", { method: "POST", body: formData })
        .then(res => {
            if (!res.ok) throw new Error();
            return res.text();
        })
        .then(responseText => {
            if (responseText === "REBOOTING") {
                toast("Network/Time Changed! Rebooting...");
                setTimeout(() => location.reload(), 5000);
            } else {
                toast("Saved Live! Timers Adjusted.");
                currentSensorInterval = localInterval;
                currentDbInterval = dbInterval;
                sensorTimer = setInterval(updateSensors, currentSensorInterval);
                statusTimer = setInterval(updateSystem, 3000);
            }
        })
        .catch(() => {
            toast("Save Failed");
            sensorTimer = setInterval(updateSensors, currentSensorInterval);
            statusTimer = setInterval(updateSystem, 3000);
        });
}

// System Initialization Execution
if (localStorage.getItem("theme") && localStorage.getItem("theme") === "dark") {
    document.body.classList.add("dark");
}

sensorTimer = setInterval(updateSensors, currentSensorInterval);
statusTimer = setInterval(updateSystem, 3000);

updateSensors();
updateSystem();