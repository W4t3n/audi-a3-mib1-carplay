// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
/* clase de pega para la prueba en el PC; solo la forma vista en los modulos de Audi */
package de.audi.atip.activator;
import org.osgi.framework.BundleContext;
public abstract class AbstractActivator implements org.osgi.framework.BundleActivator {
    public static de.audi.atip.base.IFrameworkAccess PEGA;
    protected de.audi.atip.base.IFrameworkAccess framework; protected BundleContext bundleContext;
    public void start(BundleContext c) { bundleContext = c; framework = PEGA; }
    public void stop(BundleContext c) { }
}
