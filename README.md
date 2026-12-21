# ECOGALPON SMART · Simulador 3D

Simulación 3D del prototipo ECOGALPON SMART: una granja de 4 galpones con 5,000 pollos cada uno, sensores IoT (temperatura, humedad, amoníaco, luz), servomotores de alimentación, extractores, criadoras, energía solar con respaldo en baterías, un centro de datos y la app en el celular.

**Ver en línea:** https://varafloresduvan-boop.github.io/ecogalpon-smart/

Proyecto del curso Emprendimiento e Innovación en Ingeniería Eléctrica, UNSAAC. Es una simulación conceptual con valores aproximados.

Usa [three.js](https://threejs.org) r128 (licencia MIT), incluido en `lib/`.

## Maqueta con ESP32

La carpeta [`firmware/`](firmware/) tiene el código para un ESP32 DevKit de 30 pines que maneja la maqueta física con 16 LEDs y sirve una app web por WiFi (red `ECOGALPON-SMART`, abrir `http://192.168.4.1`). Las conexiones están en [`firmware/diagrama-conexiones.png`](firmware/diagrama-conexiones.png).
