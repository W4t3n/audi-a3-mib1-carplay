// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
/* clase de pega para la prueba en el PC; solo la forma vista en los modulos de Audi */
package de.audi.atip.hmi.event;
public class KeyEvent extends ATIPEvent { final int k; public KeyEvent(int id, int tecla) { super(id); k = tecla; } public int getKeyCode() { return k; } }
