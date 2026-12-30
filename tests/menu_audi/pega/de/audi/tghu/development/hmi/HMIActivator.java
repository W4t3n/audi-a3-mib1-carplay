// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
/* clase de pega para la prueba en el PC; solo la forma vista en los modulos de Audi */
package de.audi.tghu.development.hmi;
import org.osgi.framework.*;
public class HMIActivator implements BundleActivator {
    public void start(BundleContext c) { de.audi.tghu.development.Pega.veces[2]++; } public void stop(BundleContext c) { de.audi.tghu.development.Pega.veces[2]--; }
}
