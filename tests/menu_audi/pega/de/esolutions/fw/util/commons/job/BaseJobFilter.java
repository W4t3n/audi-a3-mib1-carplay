// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
/* clase de pega para la prueba en el PC; solo la forma vista en los modulos de Audi */
package de.esolutions.fw.util.commons.job;
public class BaseJobFilter implements IJobFilter {
    public java.util.List pasan = new java.util.ArrayList(); private IJobFilter next;
    public IJobFilter getNext() { return next; } public void setNext(IJobFilter f) { next = f; } public void dump(java.io.PrintStream s) { }
    public void enqueue(Object o, int p) { pasan.add(o); if (next != null) next.enqueue(o, p); }
}
