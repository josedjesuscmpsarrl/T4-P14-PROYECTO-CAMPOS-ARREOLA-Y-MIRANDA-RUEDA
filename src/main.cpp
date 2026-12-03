#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_ADS1X15.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// --- Configuración de Pantalla OLED (Bus I2C #2) ---
#define OLED_SDA 14
#define OLED_SCL 27
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_ADDRESS 0x3C

TwoWire I2C_OLED = TwoWire(1);
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &I2C_OLED, -1);

// --- Configuración del ADS1115 (Bus I2C #1: SDA 21, SCL 22) ---
Adafruit_ADS1115 ads;

const float V_RMS = 127.0;           // Voltaje nominal residencial en México (V)
const float BURDEN_RESISTOR = 100.0; // Resistencia de carga (Ohms)
const int CT_RATIO = 2000;           // Relación del transformador de corriente
const float CALIBRACION = 5.81;      // Factor de ajuste empírico calibrado
const int SAMPLES = 500;

// --- Parámetros de Energía, Simulación y Tarifa CFE ---
// 1.0 = Tiempo real | 60.0 = 1 minuto real equivale a 1 hora simulada
const float FACTOR_TIEMPO = 60.0; 
float energia_kWh = 0.0;
unsigned long tiempoAnterior = 0;

float lecturas[SAMPLES];

// Cálculo escalonado según tarifa doméstica CFE (MXN)
float calcularCostoCFE(float kWh) {
  if (kWh <= 75.0) {
    return kWh * 1.144;
  } else if (kWh <= 140.0) {
    return (75.0 * 1.144) + ((kWh - 75.0) * 1.389);
  } else {
    return (75.0 * 1.144) + (65.0 * 1.389) + ((kWh - 140.0) * 4.067);
  }
}

void setup() {
  Serial.begin(115200);

  // 1. Inicializar Bus I2C #1 para ADS1115
  Wire.begin(21, 22);
  Wire.setClock(100000);

  if (!ads.begin(0x48, &Wire)) {
    Serial.println("Error: no se detecta el ADS1115 en 0x48");
    while (1);
  }
  ads.setGain(GAIN_ONE);               // Rango ±4.096V -> 0.125mV/bit
  ads.setDataRate(RATE_ADS1115_860SPS); // Máxima velocidad de muestreo

  // 2. Inicializar Bus I2C #2 para pantalla OLED
  I2C_OLED.begin(OLED_SDA, OLED_SCL, 400000);
  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS)) {
    Serial.println("Error: no se detecta la pantalla OLED en 0x3C");
    while (1);
  }

  // Mensaje inicial en OLED
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(10, 25);
  display.println("Medidor de Energia");
  display.display();
  delay(1500);

  tiempoAnterior = millis();
  Serial.println("Medidor de energía iniciado...");
}

void loop() {
  float sumaDC = 0;

  // 1. Adquisición de muestras y cálculo de offset DC real en A0
  for (int i = 0; i < SAMPLES; i++) {
    int16_t raw = ads.readADC_SingleEnded(0);
    lecturas[i] = raw * 0.125e-3;
    sumaDC += lecturas[i];
  }

  float offsetDC = sumaDC / SAMPLES;

  // 2. Centrado de onda y cálculo de valor eficaz (RMS)
  float sumSq = 0;
  for (int i = 0; i < SAMPLES; i++) {
    float centered = lecturas[i] - offsetDC;
    sumSq += centered * centered;
  }

  float V_RMS_CT = sqrt(sumSq / SAMPLES);
  float I_RMS_CT = V_RMS_CT / BURDEN_RESISTOR;
  float I_RMS = I_RMS_CT * CT_RATIO * CALIBRACION;

  // Filtro de umbral de ruido en vacío
  if (I_RMS < 0.05) {
    I_RMS = 0.0;
  }

  float P = V_RMS * I_RMS; // Potencia activa estimada (W)

  // 3. Integración de energía (kWh) y cálculo de costo
  unsigned long tiempoActual = millis();
  float deltaTiempoHoras = ((tiempoActual - tiempoAnterior) / 3600000.0) * FACTOR_TIEMPO;
  tiempoAnterior = tiempoActual;

  energia_kWh += (P / 1000.0) * deltaTiempoHoras;
  float costoTotal = calcularCostoCFE(energia_kWh);

  // 4. Telemetría por Monitor Serial
  Serial.print("I_RMS: "); Serial.print(I_RMS, 2); Serial.print(" A | ");
  Serial.print("Potencia: "); Serial.print(P, 1); Serial.print(" W | ");
  Serial.print("Energia: "); Serial.print(energia_kWh, 4); Serial.print(" kWh | ");
  Serial.print("Costo: $"); Serial.println(costoTotal, 3);

  // 5. Actualización de interfaz en OLED
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print("CONSUMO ACTUAL");
  display.drawLine(0, 10, 128, 10, SSD1306_WHITE);

  display.setTextSize(2);
  display.setCursor(0, 16);
  display.print(P, 1);
  display.setTextSize(1);
  display.println(" W");

  display.setCursor(0, 36);
  display.print("Corriente: ");
  display.print(I_RMS, 2);
  display.println(" A");

  display.setCursor(0, 46);
  display.print("Acum: ");
  display.print(energia_kWh, 4);
  display.println(" kWh");

  display.setCursor(0, 56);
  display.print("Costo: $");
  display.print(costoTotal, 3);

  display.display();
  delay(500);
}