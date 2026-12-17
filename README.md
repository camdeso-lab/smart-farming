                                  Smart Greenhouse (bachelor in electrical and electronics engineering - final Project): Technical Deep Dive Guide

This guide is designed for a technical audience. It breaks down the specific algorithms, control loops, and data handling techniques used in both the ESP32 microcontroller and the web application.

                            Part 1: ESP32 Firmware Deep Dive 
The firmware relies heavily on non-blocking architecture, data filtering algorithms, and state machines to ensure robust environmental control.
1) The getMoisture(int pin) Function (Trimmed Mean Filter)
Purpose:
  Capacitive soil sensors are notoriously noisy. This function implements a highly stable reading mechanism.
Technical Logic:
•	Sampling: It takes 15 consecutive analog readings (analogRead), separated by a 5ms delay.
•	Sorting (Bubble Sort): It passes the array of 15 samples to a custom sortArray() function, which uses a standard Bubble Sort algorithm to order the samples from lowest to highest.
•	Outlier Rejection: It implements a trimmed mean by dropping the 3 lowest and 3 highest values (for (int i = 3; i < numSamples - 3; i++)). This eliminates electrical spikes or anomalous ADC noise.
•	Calibration Mapping: The stable raw ADC average is mapped to a percentage using the equation: (soilDry - soilRaw) * 100.0 / (soilDry - soilWet). The constrain() function guarantees the output never exceeds the 0-100% bounds.

3) Sensor Data Filtering (O(1) Circular Buffers)
Purpose:
To prevent the actuators from rapidly toggling ON/OFF (chattering), the firmware applies moving averages to all atmospheric sensors (DHT22, BH1750, SGP30).
Technical Logic: Instead of summing an entire array every loop (which is computationally expensive O(N)), it uses an O(1) Circular Ring Buffer.
•	The Loop: indexBuffer = (indexBuffer + 1) % WINDOW_SIZE; The modulo operator ensures the index wraps back to 0, continuously overwriting the oldest data point.
•	The Math: To update the average instantly, it simply subtracts the oldest value from the running sum, adds the new reading, and calculates the mean: sommeLux -= luxBuffer[indexBuffer]; luxBuffer[indexBuffer] = lux; sommeLux += lux;

5) Payload Deserialization & NVM Storage
Purpose:
Handling incoming multi-variable strings from the web dashboard.
Technical Logic:
•	When the sub_settings MQTT feed receives a payload like "20,29,60,1000,600", the code manually parses it using payload.indexOf(',') to find the delimiters.
•	It uses payload.substring() to slice the string into discrete variables, converting them via .toFloat() and .toInt().
•	NVM (Non-Volatile Memory): These variables are immediately written to the ESP32's flash memory using the Preferences library (preferences.putFloat("t_moist", TARGET_MOISTURE)). If power is lost, the setup() block reconstructs the entire state by reading these keys back into RAM.

7) Actuator Control Logic: Hysteresis & State Machines 
Purpose:
Safe environmental regulation in Auto Mode.
Technical Logic:
•	Forced Ventilation Hysteresis: A simple threshold if (temp > 32) would cause a fan to constantly toggle if the temp hovered at 32.0. To solve this, a hysteresis state machine (isForcedVentilating) is used.
•	Activation condition (OR logic): Triggered if Temp > 32, Humidity > 60%, OR eCO2 > 600ppm.
•	Deactivation condition (AND logic with offset): The fans will only turn off when Temp < 31, Humidity < 55%, AND eCO2 < 420ppm. This 1°C / 5% gap is the hysteresis band, ensuring smooth, definitive state transitions.
•	PWM Mapping: For manual fan controls, the raw 1-255 slider value is passed through a map(fanSpeed, 1, 255, MIN_FAN_SPEED, 255) function. This guarantees the minimum duty cycle (PWM floor) is high enough to overcome the static friction of the brushless DC motors, preventing stall conditions and coil whine.

                           Part 2: Web Application Deep Dive (webapp/app.js)
The front-end acts as a remote asynchronous client, communicating via WebSockets and REST APIs.
1) Real-time MQTT over WebSockets
Purpose: Low-latency bidirectional communication without HTTP polling overhead.
Technical Logic:
•	The app uses mqtt.js to establish a persistent WebSocket connection: wss://${username}:${key}@io.adafruit.com:443/mqtt.
•	The mqttClient.on('message', ...) event listener acts as the asynchronous callback. When a packet arrives, the topic string is split (topic.split('/').pop()) to route the payload to the correct DOM element, updating the UI instantly (valTemp.textContent = ...).

2) Asynchronous REST API Fetching (Promises)
Purpose: Fetching historical data to populate the charts.
Technical Logic:
•	The fetchHistoricalData() function utilizes async/await to handle asynchronous HTTP GET requests to Adafruit IO's v2 REST API.
•	Because there are 5 different feeds (Temp, Hum, Soil, Light, CO2), requesting them sequentially would block the UI and take 5x longer.
•	Concurrent Execution: It creates an array of Promises (dataPromises) using .map(). It then invokes Promise.all(dataPromises). This fires all 5 HTTP requests simultaneously in parallel, dramatically reducing load times.
•	Data Serialization: The incoming JSON arrays are reversed (since APIs often return newest-first, but graphs render oldest-to-newest). The ISO 8601 timestamps (d.created_at) are parsed into native JavaScript Date objects to accurately align the X-axis of the datasets.

3) Chart.js Implementation
Purpose: Rendering multidimensional data.
Technical Logic:
•	The charts utilize dual Y-axes (y1 and y2). This allows data with vastly different scales (e.g., Light in Lux ranging 0-60,000 vs. eCO2 ranging 400-2,000 ppm) to be overlaid on the exact same timeline without flattening the smaller metric into a straight line.
•	The chart.update() method is called asynchronously only after all Promises resolve and the datasets are constructed, ensuring atomic DOM repaints.

                 https://ibolitra-bitirmeprojesi.netlify.app/   here it's the link of the web interface
