// DOM Elements
const aioUser = document.getElementById('aio-user');
const aioKey = document.getElementById('aio-key');
const connectBtn = document.getElementById('connect-btn');
const statusInd = document.getElementById('status-indicator');

// Values
const valTemp = document.getElementById('val-temp');
const valHum = document.getElementById('val-hum');
const valSoil = document.getElementById('val-soil');
const valLight = document.getElementById('val-light');
const valEco2 = document.getElementById('val-eco2');

// Controls
const modeToggle = document.getElementById('mode-toggle');
const manualControls = document.getElementById('manual-controls');
const btnPumpOn = document.getElementById('btn-pump-on');
const btnPumpOff = document.getElementById('btn-pump-off');
const sliderFan = document.getElementById('slider-fan');
const valFan = document.getElementById('val-fan-speed');
const sliderLed = document.getElementById('slider-led');
const valLed = document.getElementById('val-led-speed');

// Settings
const btnSaveSettings = document.getElementById('btn-save-settings');
const inputTargetMoisture = document.getElementById('input-target-moisture');
const inputTargetTemp = document.getElementById('input-target-temp');
const inputTargetHum = document.getElementById('input-target-hum');
const inputTargetLux = document.getElementById('input-target-lux');
const inputTargetEco2 = document.getElementById('input-target-eco2');

// Chart elements
const timeframeSelect = document.getElementById('timeframe-select');
let chartSoilTemp, chartLightCo2;

let mqttClient = null;

// Connect to Adafruit IO
connectBtn.addEventListener('click', () => {
    const username = aioUser.value.trim();
    const key = aioKey.value.trim();

    if (!username || !key) {
        alert("Please enter Adafruit IO Username and Key.");
        return;
    }

    // Save to local storage for convenience
    localStorage.setItem('aio-user', username);
    localStorage.setItem('aio-key', key);

    initMQTT(username, key);
    fetchHistoricalData(username, key);
});

// Load from local storage
window.addEventListener('DOMContentLoaded', () => {
    const savedUser = localStorage.getItem('aio-user');
    const savedKey = localStorage.getItem('aio-key');
    if (savedUser) aioUser.value = savedUser;
    if (savedKey) aioKey.value = savedKey;

    initCharts();
});

// Initialize MQTT WebSocket
function initMQTT(username, key) {
    if (mqttClient) mqttClient.end();

    statusInd.textContent = "Connecting...";
    statusInd.className = "disconnected";

    const brokerUrl = `wss://${username}:${key}@io.adafruit.com:443/mqtt`;
    mqttClient = mqtt.connect(brokerUrl);

    mqttClient.on('connect', () => {
        statusInd.textContent = "Connected";
        statusInd.className = "connected";

        // Subscribe to feeds
        mqttClient.subscribe(`${username}/feeds/temperature`);
        mqttClient.subscribe(`${username}/feeds/humidity`);
        mqttClient.subscribe(`${username}/feeds/soil-moisture`);
        mqttClient.subscribe(`${username}/feeds/light`);
        mqttClient.subscribe(`${username}/feeds/eco2`);
        mqttClient.subscribe(`${username}/feeds/mode-cmd`);
        mqttClient.subscribe(`${username}/feeds/settings-cmd`);
    });

    mqttClient.on('message', (topic, message) => {
        const payload = message.toString();
        const feed = topic.split('/').pop();

        if (feed === 'temperature') valTemp.textContent = `${parseFloat(payload).toFixed(1)} °C`;
        if (feed === 'humidity') valHum.textContent = `${parseFloat(payload).toFixed(1)} %`;
        if (feed === 'soil-moisture') valSoil.textContent = `${parseFloat(payload).toFixed(1)} %`;
        if (feed === 'light') valLight.textContent = `${parseFloat(payload).toFixed(1)} Lux`;
        if (feed === 'eco2') valEco2.textContent = `${payload} ppm`;
        
        if (feed === 'mode-cmd') {
            const isManual = (payload === 'MANUAL' || payload === '1' || payload === 'ON');
            modeToggle.checked = isManual;
            if (isManual) {
                manualControls.classList.remove('disabled');
            } else {
                manualControls.classList.add('disabled');
            }
        }

        if (feed === 'settings-cmd') {
            const parts = payload.split(',');
            if (parts.length >= 5) {
                inputTargetMoisture.value = parts[0];
                inputTargetTemp.value = parts[1];
                inputTargetHum.value = parts[2];
                inputTargetLux.value = parts[3];
                inputTargetEco2.value = parts[4];
            }
        }
    });

    mqttClient.on('error', (err) => {
        console.error("MQTT Error: ", err);
        statusInd.textContent = "Connection Error";
        statusInd.className = "disconnected";
    });
}

// Controls Logic
modeToggle.addEventListener('change', (e) => {
    if(!mqttClient || !mqttClient.connected) return;
    const isManual = e.target.checked;
    const username = aioUser.value.trim();
    mqttClient.publish(`${username}/feeds/mode-cmd`, isManual ? "MANUAL" : "AUTO");
});

btnPumpOn.addEventListener('click', () => publishCmd('pump-cmd', 'ON'));
btnPumpOff.addEventListener('click', () => publishCmd('pump-cmd', 'OFF'));

sliderFan.addEventListener('input', (e) => {
    valFan.textContent = e.target.value;
});
sliderFan.addEventListener('change', (e) => publishCmd('fan-cmd', e.target.value));

sliderLed.addEventListener('input', (e) => {
    valLed.textContent = e.target.value;
});
sliderLed.addEventListener('change', (e) => publishCmd('led-cmd', e.target.value));

function publishCmd(feed, value) {
    if(!mqttClient || !mqttClient.connected) {
        alert("Not connected to MQTT broker!");
        return;
    }
    const username = aioUser.value.trim();
    mqttClient.publish(`${username}/feeds/${feed}`, value.toString());
}

// Settings Logic
btnSaveSettings.addEventListener('click', () => {
    if(!mqttClient || !mqttClient.connected) {
        alert("Not connected to MQTT broker!");
        return;
    }
    const username = aioUser.value.trim();
    const moisture = inputTargetMoisture.value;
    const temp = inputTargetTemp.value;
    const hum = inputTargetHum.value;
    const lux = inputTargetLux.value;
    const eco2 = inputTargetEco2.value;
    
    const payload = `${moisture},${temp},${hum},${lux},${eco2}`;
    mqttClient.publish(`${username}/feeds/settings-cmd`, payload);
    
    const originalText = btnSaveSettings.textContent;
    btnSaveSettings.textContent = "Saved!";
    setTimeout(() => { btnSaveSettings.textContent = originalText; }, 2000);
});

// Chart.js Setup
Chart.defaults.color = '#94a3b8';
Chart.defaults.font.family = 'Inter';

function initCharts() {
    const ctx1 = document.getElementById('chart-soil-temp').getContext('2d');
    chartSoilTemp = new Chart(ctx1, {
        type: 'line',
        data: { datasets: [] },
        options: {
            responsive: true,
            maintainAspectRatio: false,
            plugins: { title: { display: true, text: 'Soil Moisture, Temperature & Humidity' } },
            scales: {
                x: { type: 'category' },
                y1: { type: 'linear', position: 'left', title: { display: true, text: 'Temperature (°C) / Humidity (%)' } },
                y2: { type: 'linear', position: 'right', title: { display: true, text: 'Soil Moisture (%)' }, grid: { drawOnChartArea: false } }
            }
        }
    });

    const ctx2 = document.getElementById('chart-light-co2').getContext('2d');
    chartLightCo2 = new Chart(ctx2, {
        type: 'line',
        data: { datasets: [] },
        options: {
            responsive: true,
            maintainAspectRatio: false,
            plugins: { title: { display: true, text: 'Light Intensity & Air Quality' } },
            scales: {
                x: { type: 'category' },
                y1: { type: 'linear', position: 'left', title: { display: true, text: 'Light (Lux)' } },
                y2: { type: 'linear', position: 'right', title: { display: true, text: 'eCO2 (ppm)' }, grid: { drawOnChartArea: false } }
            }
        }
    });
}

timeframeSelect.addEventListener('change', () => {
    const username = aioUser.value.trim();
    const key = aioKey.value.trim();
    if(username && key) fetchHistoricalData(username, key);
});

async function fetchHistoricalData(username, key) {
    const hours = timeframeSelect.value;
    
    try {
        const feeds = ['temperature', 'humidity', 'soil-moisture', 'light', 'eco2'];
        const dataPromises = feeds.map(feed => 
            fetch(`https://io.adafruit.com/api/v2/${username}/feeds/${feed}/data?hours=${hours}`, {
                headers: { 'X-AIO-Key': key }
            }).then(res => res.ok ? res.json() : [])
        );

        const results = await Promise.all(dataPromises);
        
        // Process data
        const temp = results[0].reverse();
        const hum = results[1].reverse();
        const soil = results[2].reverse();
        const light = results[3].reverse();
        const eco2 = results[4].reverse();

        // Assuming timestamps match roughly, use temp timestamps for X axis
        const labels = temp.map(d => {
            const date = new Date(d.created_at);
            return hours == 1 ? date.toLocaleTimeString([], {hour: '2-digit', minute:'2-digit'}) : date.toLocaleString([], {month: 'short', day: 'numeric', hour: '2-digit', minute:'2-digit'});
        });

        // Update Chart 1
        chartSoilTemp.data = {
            labels: labels,
            datasets: [
                { label: 'Temperature (°C)', data: temp.map(d => parseFloat(d.value)), borderColor: '#ef4444', yAxisID: 'y1', tension: 0.4 },
                { label: 'Humidity (%)', data: hum.map(d => parseFloat(d.value)), borderColor: '#3b82f6', yAxisID: 'y1', tension: 0.4 },
                { label: 'Soil Moisture (%)', data: soil.map(d => parseFloat(d.value)), borderColor: '#10b981', yAxisID: 'y2', tension: 0.4 }
            ]
        };
        chartSoilTemp.update();

        // Update Chart 2
        const labels2 = light.map(d => {
            const date = new Date(d.created_at);
            return hours == 1 ? date.toLocaleTimeString([], {hour: '2-digit', minute:'2-digit'}) : date.toLocaleString([], {month: 'short', day: 'numeric', hour: '2-digit', minute:'2-digit'});
        });
        chartLightCo2.data = {
            labels: labels2,
            datasets: [
                { label: 'Light (Lux)', data: light.map(d => parseFloat(d.value)), borderColor: '#eab308', yAxisID: 'y1', tension: 0.4 },
                { label: 'eCO2 (ppm)', data: eco2.map(d => parseFloat(d.value)), borderColor: '#8b5cf6', yAxisID: 'y2', tension: 0.4 }
            ]
        };
        chartLightCo2.update();

    } catch(err) {
        console.error("Error fetching historical data: ", err);
    }
}
