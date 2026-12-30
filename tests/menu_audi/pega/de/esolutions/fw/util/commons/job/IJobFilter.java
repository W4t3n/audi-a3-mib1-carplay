// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
/* clase de pega para la prueba en el PC; solo la forma vista en los modulos de Audi */
package de.esolutions.fw.util.commons.job;
public interface IJobFilter { IJobFilter getNext(); void setNext(IJobFilter f); void enqueue(Object o, int p); void dump(java.io.PrintStream s); }
