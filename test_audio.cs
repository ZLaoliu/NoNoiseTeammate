using System;
using System.Threading.Tasks;
using Windows.Media.Audio;
using Windows.Devices.Enumeration;

class Program {
    static async Task Main(string[] args) {
        try {
            string selector = AudioPlaybackConnection.GetDeviceSelector();
            Console.WriteLine("Selector: " + selector);
            
            DeviceInformationCollection devices = await DeviceInformation.FindAllAsync(selector);
            Console.WriteLine("Found " + devices.Count + " devices");
            
            foreach (DeviceInformation d in devices) {
                Console.WriteLine("  Name: " + d.Name);
                Console.WriteLine("  Id: " + d.Id);
            }
        } catch (Exception ex) {
            Console.WriteLine("Error: " + ex.Message);
        }
    }
}
