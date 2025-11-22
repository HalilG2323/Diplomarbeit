/* *************************************************************************************
   Diplomarbeit.cpp - Benutzerschnittstelle mit Temperatureinstellung, Datalog und Betriebszustandserfassung

   Technik: 20x4-LCD-Anzeige über I²C-Bus, die vom Benutzer über einen KY-040 Rotary Encoder bedient wird und 
   Log-Daten über die SPI-Schnittstelle via microSD-Karten-Leser-Modul mit 5V-Logik „Pegelumwandlung“ empfängt.
  
      Autor:           Halil Gelec
      Version:         1.0.1
      Datum:           11/11/2025
      Projekt-Quelle:  https://github.com/HalilG2323/C-Programme 
	  				   (ich habe keinen Problem damit mein Projekt zu teilen (deswegen kein „(C)“). 
					   Aber bitte geben Sie mir die Anerkennung, wenn Sie es verwenden.)
   
   Der „KY-040“ Rotary Encoder ist mit den folgenden Arduino Uno-Pins verbunden:
        o CLK --> Pin 2
        o DT  --> Pin 3
        o SW  --> Pin 4
        o +   --> Pin 5
        o GND --> Pin 6
   
   Das LCD ist mit den folgenden Arduino Uno-Pins verbunden:
        o GND --> GND
        o VCC --> 5V
        o SDA --> Pin A4 (SDA)
        o SCL --> Pin A5 (SCL)
  
   Hinweis! Der drückbare Drehgeber (Rotary Encoder) verwendet die I/O-Pins des Arduino Uno für GND und +5V, 
   wodurch die übrigen +5V- und GND-Pins am Arduino Uno für andere Peripheriegeräte frei bleiben.
   Dies ist möglich, da der Drehgeber weniger als die maximal zulässigen 40 mA Strom (kurzfristig!) aufnimmt, 
   die an den I/O-Pins des Arduino Uno erlaubt sind.  
   
   *** Externe Bibliotheken erforderlich ***
   Die folgenden Bibliotheken müssen heruntergeladen und in den Arduino-Ordner „libraries“
   kopiert werden, damit das Programm kompiliert:
      o OneButton         - https://github.com/mathertel/OneButton
      o LiquidCrystal_I2C - https://github.com/fdebrabander/Arduino-LiquidCrystal-I2C-library
   Bei PlatformIO in VSC werden die "libraries" nur in den Ordner "lib" eingefügt!
   ************************************************************************************* */



// Bibliotheken
#include <Arduino.h>
#include <Wire.h>
#include <OneButton.h>				// Bibliothek für die Handhabung von Tasten (Entprellen, Klicks, Langdruck)
#include <LiquidCrystal_I2C.h>		// Bibliothek für I²C-LCDs
#include <string.h>


/* Vorankündigung von Funktionen (ermöglicht Aufrufe, bevor Funktionen definiert sind, und 
   verhindert Compilerfehler, falls die Reihenfolge der Funktionen nicht folgerichtig ist) 
   
   In diesem Fall ist es ein Prototyp für eine Funktion, die in einer Interrupt-Routine
   aufgerufen wird und daher vor dieser Routine bekannt sein muss. */

// Funktions-Prototypen   
void rotaryRight();
void rotaryLeft();

// Menü-Prototypen 	
void drawMenu();
void drawSelectedItem();
int firstSelectableIndex(int menuSel);
int lastSelectableIndex(int menuSel);

// Prototyp: Vordeklaration einer Funktion 

// Info: Eine Funktion mit „void“ gibt keinen Wert zurück, sie führt nur Befehle aus!



// -------------------- Menü-Logik --------------------

// Top-Level-Menü (Hauptmenü)
const char* menuItems[] = { "Temperatureinst.", "Fehler" };
const uint8_t menuCount = sizeof(menuItems) / sizeof(menuItems[0]);

// Submenüs
const char* tempInstItems[] = { "SOLL-TEMPERATUREN:", "Wunsch:  60\xDF""C", "Mindest: 20\xDF""C", "Zurueck" };
const uint8_t tempInstCount = sizeof(tempInstItems) / sizeof(tempInstItems[0]);

const char* errorItems[] = { "Betriebszustand:", "Pumpe defekt", "Uebertemperatur", "Stoerung", "Mom. keine Fehler", "Zurueck" };
const uint8_t errorCount = sizeof(errorItems) / sizeof(errorItems[0]);

volatile int menuIndex = 0;     			 // aktuell markierter Eintrag im aktuellen Menü
volatile int menuSelected = -1; 			 /* -1 = Top-Level-Menü wird angezeigt (noch kein Submenü betreten)
                                   			    0  = Temperatur-Sub-Menü aktiv
                                   			    +1 = Fehler-Submenü aktiv */
volatile int submenuIndex = 0;   			 // Auswahl innerhalb eines Submenüs
volatile int submenuTop = 0;    			 // Startindex oben für längere Submenüs (Scroll-Funktion)
volatile bool menuActive = false; 			 // true = Menü sichtbar / false = Idle-Anzeige (Leerlaufbildschirm)
volatile bool lcdNeedsUpdate = true;		 // true = LCD muss aktualisiert werden

// Timestamp (Zeitstempel) der letzten Menüaktivität (in Millisekunden)
unsigned long menuLastActivity = 0;

// Definition der verwendeten I/O-Pins
#define PIN_ROTARY_CLK    2   				 // wird verwendet, um Interrupts über das CLK-Signal zu erzeugen
#define PIN_ROTARY_DAT    3  				 // wird verwendet, um das DT-Signal auszulesen
#define PIN_ROTARY_SW     4   				 // wird für den Druckschalter des Drehgebers verwendet
#define PIN_ROTARY_5V     5   				 // auf HIGH setzen, damit dies der 5V-Pin für den Drehgeber wird
#define PIN_ROTARY_GND    6   				 // auf LOW setzen, damit dies der GND-Pin für den Drehgeber wird

/* Die meisten I²C-LCDs haben eine I²C-Adresse, die entweder 0x27 oder 0x3F ist.
   Wenn das LCD mit der ersten Adresse nicht funktioniert, einfach die andere probieren */
#define LCD_I2C_ADDRESS     0x27

// Definierung der Größe des LCDs. Die meisten LCDs haben entweder 16x2- oder 20x4-Zeichen
#define LCD_ROW_COUNT       4    			 // Anzahl der Zeilen
#define LCD_COL_COUNT       20   		     // Anzahl der Zeichen pro Zeile

// Die OneButton-Klasse behandelt das Entprellen und erkennt Tastendrücke

// Zusatz (Einschub): LED-Ausgang wird auf Pin 8 geschaltet -> Überall, wo PIN_LED steht, wird stattdessen die Zahl 8 eingesetzt.
#define PIN_LED           8

OneButton btnRot(PIN_ROTARY_SW, HIGH);		 // Drehgeber-Auswahlknopf

LiquidCrystal_I2C lcd(LCD_I2C_ADDRESS, LCD_COL_COUNT, LCD_ROW_COUNT);

// Deaktiviert die Interrupts des drückbaren Drehgebers, während das LCD aktualisiert wird
byte rotaryDisabled;

volatile byte aFlag = 0;         			 /* Dieses Flag wird gesetzt, wenn am PinA eine steigende Flanke erkannt wird. 
												Es signalisiert, dass der Drehgeber eine Rastposition erreicht hat.		 	 		 */ 
volatile byte bFlag = 0;         			 /* Dieses Flag wird gesetzt, wenn am PinB eine steigende Flanke erkannt wird. 
												Es signalisiert, dass der Drehgeber eine Rastposition erreicht hat.	 
						                        (zur entgegengesetzten Richtung, wenn aFlag gesetzt ist) 			  	   			 */
volatile byte reading = 0;     			     /* speichert die aktuellen Pegel von PinA und PinB, die von den Interrupt-Pins 
												eingelesen werden, bevor überpüft wird, ob bis zum genauen Rastpunkt gedreht wurde   */

// Info: Die Flags verhindern, dass die Interrupts sofort jede kleine Bewegung auswerten und tragen dazu bei, dass nur dann reagiert wird, 
//       wenn ein voller Rastpunkt erreicht wurde.

// Ohne diese Flags würde der Drehgeber z. B. mehrfach auf jede kleine Drehbewegung (richtungsunabhängig) reagieren und zwischen den 
// Menüpunkten „hin- und herspringen“.

/* **************************************************************************************
   Rotary Encoder Interrupt- und Navigationslogik
 
   Diese Funktionen verarbeiten die Signale des KY-040 Drehgebers. 
   PinA() und PinB() werden bei jeder Drehbewegung über Interrupts aufgerufen, 
   um die Richtung zu erkennen und den aktuellen Menüeintrag anzupassen.
   rotaryRight() und rotaryLeft() bewegen die Markierung im Menü nach oben oder unten.
   rotaryClick() bestätigt die Auswahl des aktuellen Menüeintrags.
   ************************************************************************************** */

// PinA() - Wird vom Interrupt-Pin aufgerufen, wenn der Drehgeber gedreht wird
void PinA() {

	if (rotaryDisabled) return;

	cli();                     	             // Stoppt Interrupts, bevor die Pin-Werte ausgelesen werden
		                                     // Liest alle acht Pin-Werte ein und entfernt alle außer den Werten von PinA und PinB
	reading = PIND & 0xC;

// Prüft, ob beide Pins an der Rastposition (HIGH) sind und ob wir an dieser Pin-Flanke eine Rastposition erwarten
	if (reading == B00001100 && aFlag) {
		rotaryLeft();
		bFlag = 0; 							// Flags für die nächste Drehung zurücksetzen
		aFlag = 0; 							// Flags für die nächste Drehung zurücksetzen
	}
	// Ein Signal, dass wir von PinB erwarten, welches den Übergang zur Rastposition von der freien Drehung aus erkennt
	else if (reading == B00000100) bFlag = 1;
	sei(); 									// Interrupts wieder aktivieren
}

// PinB() - Wird vom Interrupt-Pin aufgerufen, wenn der Drehgeber gedreht wird
void PinB() {

	if (rotaryDisabled) return;

	cli();                      			// Stoppt Interrupts, bevor die Pin-Werte ausgelesen werden
		                       				// Liest alle acht Pin-Werte ein und entfernt alle außer den Werten von PinA und PinB
	reading = PIND & 0xC;
	// Prüft, ob beide Pins an der Rastposition (HIGH) sind und ob wir an dieser Pin-Flanke eine Rastposition erwarten
	if (reading == B00001100 && bFlag) {
		rotaryRight();
		bFlag = 0; 							// Flags für die nächste Drehung zurücksetzen
		aFlag = 0;							// Flags für die nächste Drehung zurücksetzen
	}
	// Ein Signal, dass wir von PinA erwarten, welches den Übergang zur Rastposition von der freien Drehung aus erkennt
	else if (reading == B00001000) aFlag = 1;
	sei(); 									// Interrupts wieder aktivieren
}

// ****************************************************************************
// rotaryRight() - Der Drehgeber wird um einen Rastpunkt nach rechts (im Uhrzeigersinn) gedreht
// ****************************************************************************
void rotaryRight()
{
	// Prüfung, ob Drehgeber-Interrupts deaktiviert sind (z. B. während LCD-Update)
	if (rotaryDisabled) return;
	// Aktivierung des Menüs, sofern das Menü noch nicht sichtbar ist
	if (!menuActive) menuActive = true;
	if (menuSelected < 0) {
		// Top-Level-Menü-Navigation (kein Untermenü aktiv)
		menuIndex++;								  // Einen Eintrag nach unten bewegen
		if (menuIndex >= menuCount) menuIndex = 0;	  // Ring-Navigation: Wenn über das Ende hinaus gescrollt wird, wieder zum Anfang springen
	} else {
		// Submenü-Navigation
		if (menuSelected == 0) {					  // Untermenü-Temperatureinstellungen
			int first = firstSelectableIndex(menuSelected);
			int last = lastSelectableIndex(menuSelected);
			submenuIndex++;						      // Einen Untermenü-Eintrag nach unten bewegen
			if (submenuIndex > last) submenuIndex = last;
			if (submenuIndex < first) submenuIndex = first;
		} else if (menuSelected == 1) {				  // Untermenü-Fehler-Liste (scrollbares Menü)
			int first = firstSelectableIndex(menuSelected);
			int last = lastSelectableIndex(menuSelected);
			submenuIndex++;
			if (submenuIndex > last) submenuIndex = last;
			// Anzeige-Fenster scrollen, damit Auswahl sichtbar bleibt
			if (submenuIndex > submenuTop + (LCD_ROW_COUNT - 1)) submenuTop = submenuIndex - (LCD_ROW_COUNT - 1);
			if (submenuIndex < first) submenuIndex = first;
		}
	}
	// LCD muss neu gezeichnet werden, um die Änderung zu zeigen
	// Menüaktivität erneuern (Timeout zurücksetzen)
	menuLastActivity = millis();
	lcdNeedsUpdate = true;
}

// **********************************************************************************
// rotaryLeft() - Der Drehgeber wird um einen Rastpunkt nach links (entgegen dem Uhrzeigersinn) gedreht
// **********************************************************************************
void rotaryLeft()
{
	// Prüfung, ob Drehgeber-Interrupts deaktiviert sind (z. B. während LCD-Update)
	if (rotaryDisabled) return;
	// Aktivierung des Menüs, sofern das Menü noch nicht sichtbar ist
	if (!menuActive) menuActive = true;
	if (menuSelected < 0) {
		// Top-Level-Menü-Navigation (kein Untermenü aktiv)
		menuIndex--;								  // Einen Eintrag nach oben bewegen
		if (menuIndex < 0) menuIndex = menuCount - 1; // Ring-Navigation: Wenn über den Anfang hinaus gescrollt wird, zum Ende springen
	} else {
		// Submenu-Navigation
		if (menuSelected == 0) {					  // Untermenü-Temperatureinstellungen
			int first = firstSelectableIndex(menuSelected);
			submenuIndex--;					          // Einen Untermenü-Eintrag nach oben bewegen
			if (submenuIndex < first) submenuIndex = first;
		} else if (menuSelected == 1) {			      // Untermenü-Fehler-Liste (scrollbares Menü)
			int first = firstSelectableIndex(menuSelected);
			submenuIndex--;
			if (submenuIndex < first) submenuIndex = first;
			// Anzeige-Fenster scrollen, damit Auswahl sichtbar bleibt
			if (submenuIndex < submenuTop) submenuTop = submenuIndex;
		}
	}
	// LCD muss neu gezeichnet werden, um die Änderung zu zeigen
	// Menüaktivität erneuern (Timeout zurücksetzen)
	menuLastActivity = millis();
	lcdNeedsUpdate = true;
}

// ****************************************************************************
// rotaryClick() - Der Druckschalter des Drehgebers wird betätigt
// ****************************************************************************
void rotaryClick()
{
	// Führt nur aus, wenn Drehgeber-Interrupts aktiv sind
	if (!rotaryDisabled) {
		// Solange das Leerlauf-Bildschirm angezeigt wird, werden die Klicks ignoriert!
		if (!menuActive) return;
		if (menuSelected < 0) {
			// Ausgewählten Top-Level-Menüpunkt betreten
			menuSelected = menuIndex;
			// Setze die initiale Auswahl auf das erste auswählbare Element (Header bei 0 ist nicht auswählbar!)
			submenuIndex = firstSelectableIndex(menuSelected);
			submenuTop = 0;
		} else {
			// Im Submenü: Bei Auswahl von „Zurück“ wieder ins Top-Level-Menü wechseln
			if (menuSelected == 0 && submenuIndex == (int)tempInstCount - 1) {
				menuSelected = -1;
				menuActive = true;
			} else if (menuSelected == 1 && submenuIndex == (int)errorCount - 1) {
				menuSelected = -1;
				menuActive = true;
			} else {
			// Andere Elemente: aktuell wurde keine Aktion vorgesehen (kann später ergänzt werden)
			}
		}
		// LCD muss neu gezeichnet werden, damit die Änderungen sichtbar werden
		// Menüaktivität erneuern (Timeout zurücksetzen)
		menuLastActivity = millis();
		lcdNeedsUpdate = true;
	}
}

// ****************************************************************************
// Funktionen zur Anzeige von Leerlaufbildschirm, Menü und Submenüs
// ****************************************************************************
void drawMenu()
{
	// Wenn das Menü nicht aktiv ist dann die Startseite (Idle-Anzeige) anzeigen
	if (!menuActive) {
		rotaryDisabled = 1;
		lcd.clear();
		// Zeile 1
		lcd.setCursor(0, 0);
		lcd.print(F("IST-TEMPERATUREN:"));
		// Zeile 2
		lcd.setCursor(0, 1);
		lcd.print(F("Temperatur 1: 40\xDF""C"));
		// Zeile 3
		lcd.setCursor(0, 2);
		lcd.print(F("Temperatur 2: 50\xDF""C"));
		// Zeile 4
		lcd.setCursor(0, 3);
		lcd.print(F("Temperatur 3: 60\xDF""C"));
		rotaryDisabled = 0;
		lcdNeedsUpdate = false;
		return;
	}

	// Wenn das Menü aktiv ist dann das Top-Level Menü anzeigen 
	rotaryDisabled = 1;
	lcd.clear();
	lcd.setCursor(0, 0);
	lcd.print(F("Menue:"));
	// Top-Level-Menü-Einträge auf den Zeilen 1 bis n anzeigen

	// Zeile 1
	lcd.setCursor(0, 1);
	if (menuIndex == 0) lcd.print(F("> ")); else lcd.print(F("  "));
	lcd.print(menuItems[0]);
	// Zeile 2
	lcd.setCursor(0, 2);
	if (menuIndex == 1) lcd.print(F("> ")); else lcd.print(F("  "));
	lcd.print(menuItems[1]);
	// Zeile 3 bleibt leer oder kann weitere Einträge zeigen
	rotaryDisabled = 0;
	lcdNeedsUpdate = false;
}

void drawSelectedItem()
{
	rotaryDisabled = 1;
	lcd.clear();
	// Submenu: Temperatureinst. anzeigen
	if (menuSelected == 0) {
		// Zeige alle auswählbaren Einträge (bis zu 4 Zeilen)
		for (uint8_t r = 0; r < tempInstCount && r < LCD_ROW_COUNT; ++r) {
			lcd.setCursor(0, r);
			if ((int)r == submenuIndex) lcd.print(F("> ")); else lcd.print(F("  "));
			lcd.print(tempInstItems[r]);
		}
	}
	// Submenu: Fehler-Liste anzeigen
	else if (menuSelected == 1) {
		/* Fehler-Liste kann länger sein als das Display anzeigen kann
		   Zeige ein „Fenster“ ab submenuTop, damit die Auswahl sichtbar bleibt
		   submenuTop ist der Index des ersten Eintrags */
		uint8_t line = 0;
		for (int i = submenuTop; i < (int)errorCount && line < LCD_ROW_COUNT; ++i, ++line) {
			lcd.setCursor(0, line);
			// Markierung des aktuell ausgewählten Eintrags
			if (i == submenuIndex) lcd.print(F("> ")); else lcd.print(F("  "));
			lcd.print(errorItems[i]);
		}
	} 
	rotaryDisabled = 0;							 	 // Interrupts wieder aktivieren
	lcdNeedsUpdate = false;						 	 // Anzeige wurde aktualisiert
}

// Gibt den Index des ersten auswählbaren Elements eines Submenüs zurück
// Header (Index 0) ist nicht auswählbar
int firstSelectableIndex(int menuSel) {
	if (menuSel == 0) return 1; 					 // Submenü: Temperatureinst.
	if (menuSel == 1) return 1; 					 // Submenü: Fehler-Liste
	return 0;										 // Standardfall (falls unbekanntes Menü)
}

// Gibt den Index des letzten auswählbaren Elements eines Submenüs zurück
int lastSelectableIndex(int menuSel) {
	if (menuSel == 0) return (int)tempInstCount - 1; // Submenü: Temperatureinst.
	if (menuSel == 1) return (int)errorCount - 1;	 // Submenü: Fehler-Liste
	return 0;										 // Standardfall (falls unbekanntes Menü)
}

// **********************************************************************************************
// initializeRotaryEncoder() - Initialisiert die Pins und Interrupt-Funktionen für den Drehgeber
// **********************************************************************************************
void initializeRotaryEncoder()
{
	// Setzt die Richtung der I/O-Pins
	pinMode(PIN_ROTARY_CLK, INPUT_PULLUP);
	pinMode(PIN_ROTARY_DAT, INPUT_PULLUP);
	pinMode(PIN_ROTARY_SW, INPUT_PULLUP);
	pinMode(PIN_ROTARY_GND, OUTPUT);
	pinMode(PIN_ROTARY_5V, OUTPUT);

	// Setzt die 5V- und GND-Pins für den Drehgeber
	digitalWrite(PIN_ROTARY_GND, LOW);
	digitalWrite(PIN_ROTARY_5V, HIGH);

	// Initialisiert den LED-Pin als Ausgang und schaltet die LED ein (Pin 8):
	pinMode(PIN_LED, OUTPUT);
	digitalWrite(PIN_LED, HIGH);

	/* Setzt Interrupts auf PinA und PinB, die auf eine steigende Flanke reagieren und die 
	Interrupt-Service-Routinen "PinA" bzw. "PinB" ausführen */
	attachInterrupt(0, PinA, RISING);
	attachInterrupt(1, PinB, RISING);

	// Definiert die Funktionen für den Drehgeber-Knopf: Einzelklick
	btnRot.attachClick(&rotaryClick);
	rotaryDisabled = 0;
}

// ****************************************************************************
// initializeLcd() - Initialisierung des LCDs und Anzeige der Startnachricht 
// ****************************************************************************
void initializeLcd()
{
	lcd.begin();
	lcd.backlight();
	lcd.clear();
	lcd.setCursor(0, 0);
	lcd.print(F("Benutzer-Schnittst.-"));
  lcd.setCursor(0, 1);
	lcd.print(F("Heizungssteuerung"));
  lcd.setCursor(0, 3);
	lcd.print(F("System startet..."));
  delay(5000);
}

// ****************************************************************************
// updateLcd() - Zeichnet das Menü oder Submenü auf dem LCD neu, falls Änderungen vorliegen
// ****************************************************************************
void updateLcd()
{
	// Sorgt dafür, dass nur aktualisiert wird, wenn es notwendig ist
	if (!lcdNeedsUpdate) return;
	if (menuSelected >= 0) drawSelectedItem();
	else drawMenu();
}

// ****************************************************************************
// setup() - Initialisierungsfunktion
// ****************************************************************************
void setup()
{
	initializeRotaryEncoder();
	initializeLcd();
}

// ****************************************************************************
// loop() - Hauptprogrammschleife
// ****************************************************************************
void loop()
{
	btnRot.tick();

	// Menü-Timeout: nach 10 Sekunden Inaktivität zurück zum Leerlaufbildschirm
	if (menuActive) {
		unsigned long now = millis();
		if (now - menuLastActivity >= 10000UL) { // Hier ist die Time-Out-Zeit in Millisekunden
			menuActive = false;
			menuSelected = -1;
			lcdNeedsUpdate = true;
		}
	}

	updateLcd();
	delay(50);

	// Test für GitHub

}