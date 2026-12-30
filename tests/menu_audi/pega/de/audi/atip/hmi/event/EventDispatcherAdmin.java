// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
/* clase de pega para la prueba en el PC; solo la forma vista en los modulos de Audi */
package de.audi.atip.hmi.event;
import de.esolutions.fw.util.commons.job.IJobFilter;
public interface EventDispatcherAdmin { void addEventFilter(IJobFilter f); void removeEventFilter(IJobFilter f); }
