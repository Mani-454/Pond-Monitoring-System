int sensorPin = 2;
void setup()
{ 
  Serial.begin(115200);
}
void loop() {
  int sensorValue = analogRead(sensorPin);
  //Serial.println(sensorValue);
  int turbidity = map(sensorValue, 0, 1650, 1000, 0);
  if(turbidity < 0){
    turbidity = 0;
  }
  Serial.print("turbidity:");
  Serial.println(turbidity);
  delay(1000);
}
