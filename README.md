# HDALedFix

Enciende el LED de mute (HP 250 G9, ALC236, ID 103c:89a0) siguiendo el mute de macOS.
Escribe COEF 0x07 bit 0 del nodo 0x20 por la Immediate Command Interface del controlador HDA 8086:51C8.

Boot-args (todos opcionales, usar decimales):
- hdaledtest=1  : al arrancar (15 s) hace 3 ciclos encendido/apagado de 3 s para ver si el LED responde
- hdaledidx=N   : indice COEF (por defecto 7)
- hdaledbit=N   : bit (por defecto 0)
- hdaledinv=1   : invierte la polaridad
- hdaledoff=1   : desactiva el kext

Variante alterna (COEF 0x34 bit 5, LED encendido con 0): hdaledidx=52 hdaledbit=5 hdaledinv=1

Ver estado:  ioreg -l -w0 | grep HDALedFix
