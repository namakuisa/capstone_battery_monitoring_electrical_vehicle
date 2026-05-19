#include <ESP8266WiFi.h>
#include <PubSubClient.h>
#include <WiFiClientSecure.h>
#include <SoftwareSerial.h>
#include <TinyGPS++.h>

// =================================================================
// == KONFIGURASI PENGGUNA (MQTT & WIFI) ==
// =================================================================
const char* ssid = "GratisX6";
const char* password = "hehehehe";
const char* mqtt_server = "b2768521dac84b908c1d7eb68bf58c97.s1.eu.hivemq.cloud";
const char* mqtt_user = "coba1";
const char* mqtt_pass = "IsaMaliki12";
const int mqtt_port = 8883;

const char* pub_topic = "baterai/status";
const char* sub_topic = "baterai/perintah";

// =================================================================
// == KONFIGURASI GPS (SOFTWARE SERIAL) ==
// =================================================================
// Pin SoftwareSerial: D6 = GPIO12 (RX), D5 = GPIO14 (TX)
SoftwareSerial ss(12, 14);
TinyGPSPlus gps;
const long gpsBaudRate = 9600;

// =================================================================
// == KONFIGURASI BATERAI DAN PIN ==
// =================================================================
const int analogPin = A0; 		        // Pin analog (Pembacaan Tegangan)
const float maxNodeMCUVoltage = 3.3; 	// Tegangan maks NodeMCU (3.3V)
const float voltageDividerRatio = 16.0; // Rasio Pembagi Tegangan

// Rentang Tegangan Baterai Sepeda Listrik 48V
const float maxBatteryVoltage = 54.6; // Tegangan penuh (sekitar 13S Li-ion)
const float minBatteryVoltage = 40.0; // Tegangan kosong / cut-off

// =================================================================
// == VARIABEL GLOBAL ==
// =================================================================
float batteryVoltage = 0.0; 	// Tegangan baterai aktual
int batteryPercentage = 0; 	    // Persentase baterai (0-100)
float currentLatitude = 0.0;    // Latitude GPS
float currentLongitude = 0.0;   // Longitude GPS

unsigned long lastMsg = 0;
const long publishInterval = 5000; // Interval publikasi (5 detik)
const long gpsTimeout = 5000;      // Timeout cek GPS

WiFiClientSecure espClient;
PubSubClient client(espClient);


// --- DEKLARASI FUNGSI ---
void setup_wifi();
void reconnect();
void callback(char* topic, byte* payload, unsigned int length);
void read_battery_status();
void read_gps_data();
void publish_status();

// ---------------------- SETUP ----------------------
void setup() {
	Serial.begin(9600); 	// Serial Monitor
	ss.begin(gpsBaudRate); 	// Serial untuk modul GPS

	pinMode(LED_BUILTIN, OUTPUT);
	digitalWrite(LED_BUILTIN, HIGH); // Matikan LED di awal
	pinMode(analogPin, INPUT); 		 // Inisialisasi pin analog

	setup_wifi();

	// Opsi untuk HiveMQ Cloud: Melewati validasi sertifikat.
	espClient.setInsecure();

	client.setServer(mqtt_server, mqtt_port);
	client.setCallback(callback);

	Serial.println("System Initialized.");
	Serial.println("Waiting for GPS signal...");
}

// ---------------------- LOOP ----------------------
void loop() {
	if (!client.connected()) {
		reconnect();
	}
	client.loop(); // Menjaga koneksi dan memproses pesan masuk

	// 1. Baca data GPS secara terus menerus
	read_gps_data();

	// 2. Mengirim status baterai dan lokasi setiap publishInterval
	unsigned long now = millis();
	if (now - lastMsg > publishInterval) {
		lastMsg = now;

		read_battery_status(); // Baca dan hitung status baterai
		publish_status(); 		 // Publikasikan data baru
	}

	// Cek jika GPS tidak terdeteksi setelah gpsTimeout
	if (millis() > gpsTimeout && gps.charsProcessed() < 10 && lastMsg == 0)
	{
		Serial.println(F("No GPS detected: check wiring or baud rate."));
	}
}

// ---------------------- IMPLEMENTASI FUNGSI KHUSUS ----------------------

/**
 * @brief Menghubungkan ke jaringan WiFi.
 */
void setup_wifi() {
	delay(10);
	Serial.println("\nMenghubungkan ke WiFi...");

	WiFi.mode(WIFI_STA);
	WiFi.begin(ssid, password);

	while (WiFi.status() != WL_CONNECTED) {
		delay(500);
		Serial.print(".");
	}

	Serial.println("\nWiFi terhubung!");
	Serial.print("Alamat IP: ");
	Serial.println(WiFi.localIP());
}

/**
 * @brief Dipanggil setiap kali ada pesan MQTT masuk ke topik yang di-subscribe.
 */
void callback(char* topic, byte* payload, unsigned int length) {
	Serial.print("Pesan diterima di topik [");
	Serial.print(topic);
	Serial.print("] Pesannya: ");

	String message;
	for (unsigned int i = 0; i < length; i++) {
		message += (char)payload[i];
	}
	Serial.println(message);

	if (String(topic) == String(sub_topic)) {
		if (message == "ON") {
			digitalWrite(LED_BUILTIN, LOW); // LED ON
		} else if (message == "OFF") {
			digitalWrite(LED_BUILTIN, HIGH); // LED OFF
		} else if (message == "request_status") {
			// Perintah untuk segera mengirim status
			read_gps_data();
			read_battery_status();
			publish_status();
		}
	}
}

/**
 * @brief Mencoba menyambung ulang koneksi ke MQTT broker.
 */
void reconnect() {
	while (!client.connected()) {
		Serial.print("Mencoba koneksi ke MQTT broker...");

		String clientId = "NodeMCUClient-";
		clientId += String(random(0xffff), HEX); // Client ID acak

		// Koneksi menggunakan username dan password
		if (client.connect(clientId.c_str(), mqtt_user, mqtt_pass)) {
			Serial.println("Berhasil terhubung!");
			client.publish(pub_topic, "NodeMCU online");
			client.subscribe(sub_topic);

		} else {
			Serial.print("Gagal, kode error = ");
			Serial.print(client.state());
			Serial.println(" Mencoba lagi dalam 5 detik.");
			delay(5000);
		}
	}
}

// ---------------------- FUNGSI PEMBACAAN DATA ----------------------

/**
 * @brief Membaca tegangan dari pin analog dan menghitung status baterai (V & %).
 */
void read_battery_status() {
	int adcValue = analogRead(analogPin);
	float nodeMcuVoltage = ((float)adcValue / 1024.0) * maxNodeMCUVoltage;

	// Konversi ke Tegangan Baterai Aktual (V_in)
	batteryVoltage = nodeMcuVoltage * voltageDividerRatio;

	// Hitung Persentase Baterai (Linear)
	float clampedVoltage = constrain(batteryVoltage, minBatteryVoltage, maxBatteryVoltage);

	batteryPercentage = round(
		((clampedVoltage - minBatteryVoltage) / (maxBatteryVoltage - minBatteryVoltage)) * 100.0
	);

	batteryPercentage = constrain(batteryPercentage, 0, 100);

	Serial.print(" [BATERAI] V_Baterai: "); Serial.print(batteryVoltage, 2);
	Serial.print("V | Persen: "); Serial.print(batteryPercentage); Serial.println("%");
}

/**
 * @brief Memproses data serial dari modul GPS dan menyimpan Latitude/Longitude.
 */
void read_gps_data() {
	while (ss.available() > 0) {
		if (gps.encode(ss.read())) {
			if (gps.location.isValid()) {
				currentLatitude = gps.location.lat();
				currentLongitude = gps.location.lng();

				Serial.print(" [GPS] Latitude: ");
				Serial.print(currentLatitude, 6);
				Serial.print(" | Longitude: ");
				Serial.println(currentLongitude, 6);
			} else {
				Serial.println(" [GPS] INVALID/Waiting for fix");
			}
		}
	}
}

/**
 * @brief Mempublikasikan status (baterai & lokasi) ke topik MQTT dalam format JSON.
 */
void publish_status() {
	char payload[200];

	// Format JSON: {"voltage":V, "percentage":%, "lat":LATTITUDE, "lon":LONGITUDE}
	snprintf(payload, 200,
		"{\"voltage\":%.2f, \"percentage\":%d, \"lat\":%.6f, \"lon\":%.6f}",
		batteryVoltage,
		batteryPercentage,
		currentLatitude,
		currentLongitude);

	Serial.print(" [MQTT] Mengirim pesan: ");
	Serial.println(payload);

	client.publish(pub_topic, payload);
}